#include "Common/Web/WebPickedFiles.h"

#include <emscripten/em_asm.h>
#include <emscripten/em_js.h>
#include <emscripten/threading.h>
#include <emscripten/wasmfs.h>

// The WasmFS backend classes are internal to emsdk, so an emsdk update can change them.
#include "backend.h"
#include "file.h"
#include "memory_backend.h"
#include "wasmfs.h"

#include <algorithm>
#include <errno.h>
#include <math.h>
#include <memory>
#include <mutex>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace
{

// picked-reader.js reads the fields of the request by their word index.
struct ReadRequest
{
	volatile int32_t state; // 0 idle, 1 asked, 2 answered, 3 the reader is gone
	uint32_t file;
	uint32_t offsetLow;
	uint32_t offsetHigh;
	uint32_t length;
	uint32_t buffer;
	int32_t result; // bytes read, or a negative errno
};

alignas(8) ReadRequest g_request;
std::mutex g_requestMutex;

// The reader worker holds the File objects and reads the slice straight into the game memory, one request at a time.
ssize_t readPicked(uint32_t file, uint8_t *buffer, size_t length, off_t offset)
{
	std::lock_guard<std::mutex> lock(g_requestMutex);
	g_request.file = file;
	g_request.offsetLow = uint32_t(uint64_t(offset));
	g_request.offsetHigh = uint32_t(uint64_t(offset) >> 32);
	g_request.length = uint32_t(length);
	g_request.buffer = uint32_t(uintptr_t(buffer));
	int32_t expected = 0;
	if (!__atomic_compare_exchange_n(&g_request.state, &expected, 1, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
	{
		return -EIO;
	}
	emscripten_futex_wake(&g_request.state, 1);
	while (__atomic_load_n(&g_request.state, __ATOMIC_SEQ_CST) == 1)
	{
		emscripten_futex_wait(&g_request.state, 1, INFINITY);
	}
	const int32_t result = g_request.result;
	expected = 2;
	if (!__atomic_compare_exchange_n(&g_request.state, &expected, 0, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
	{
		return -EIO;
	}
	return result;
}

class PickedFile : public wasmfs::DataFile
{
	// Each request costs the reader a File slice, so reads below a block come from a read ahead block.
	static constexpr size_t kBlock = 256 * 1024;
	static constexpr size_t kMaxRequest = 1u << 30;

	uint32_t index;
	off_t size;
	int openCount = 0;
	std::vector<uint8_t> block;
	off_t blockOffset = 0;

	// WasmFS locks the file around each call, so the block needs no lock of its own.
	int open(wasmfs::oflags_t) override
	{
		++openCount;
		return 0;
	}
	int close() override
	{
		if (--openCount == 0)
		{
			std::vector<uint8_t>().swap(block);
		}
		return 0;
	}
	int flush() override { return 0; }
	off_t getSize() override { return size; }
	int setSize(off_t) override { return -EROFS; }
	ssize_t write(const uint8_t *, size_t, off_t) override { return -EROFS; }

	ssize_t read(uint8_t *buffer, size_t length, off_t offset) override
	{
		if (offset >= size)
		{
			return 0;
		}
		length = size_t(std::min<off_t>(off_t(length), size - offset));
		if (length >= kBlock)
		{
			// A short read makes the caller ask for the rest.
			return readPicked(index, buffer, std::min(length, kMaxRequest), offset);
		}
		if (block.empty() || offset < blockOffset || offset + off_t(length) > blockOffset + off_t(block.size()))
		{
			// Two blocks from the block start hold any read below a block.
			const off_t start = offset - offset % kBlock;
			block.resize(size_t(std::min<off_t>(kBlock * 2, size - start)));
			const ssize_t got = readPicked(index, block.data(), block.size(), start);
			if (got < 0)
			{
				block.clear();
				return got;
			}
			block.resize(size_t(got));
			blockOffset = start;
			if (offset >= blockOffset + got)
			{
				return 0;
			}
		}
		const size_t copied = std::min(length, size_t(blockOffset + off_t(block.size()) - offset));
		memcpy(buffer, block.data() + (offset - blockOffset), copied);
		return ssize_t(copied);
	}

public:
	PickedFile(mode_t mode, wasmfs::backend_t backend, uint32_t index, off_t size)
		: DataFile(mode, backend), index(index), size(size) {}
};

// Files the game creates later in a picked folder live in memory and are gone after a reload.
class PickedBackend : public wasmfs::Backend
{
public:
	bool creatingPicked = false;
	uint32_t pickedIndex = 0;
	off_t pickedSize = 0;

	std::shared_ptr<wasmfs::DataFile> createFile(mode_t mode) override
	{
		if (creatingPicked)
		{
			return std::make_shared<PickedFile>(mode, this, pickedIndex, pickedSize);
		}
		return std::make_shared<wasmfs::MemoryDataFile>(mode, this);
	}
	std::shared_ptr<wasmfs::Directory> createDirectory(mode_t mode) override
	{
		return std::make_shared<wasmfs::MemoryDirectory>(mode, this);
	}
	std::shared_ptr<wasmfs::Symlink> createSymlink(std::string target) override
	{
		return std::make_shared<wasmfs::MemorySymlink>(target, this);
	}
};

EM_JS_DEPS(genonline_picked_files, "$stringToNewUTF8");

// The page answers with one line per picked file, the size and the path below the mount split by a tab.
char *attachPickedFiles(ReadRequest *request)
{
	return (char *)MAIN_THREAD_EM_ASM_PTR({
		const picked = Module['pickedFiles'];
		return picked ? stringToNewUTF8(picked.attach(wasmMemory, $0)) : 0;
	}, request);
}

bool makeParents(const std::string &path)
{
	for (size_t at = path.find('/', 1); at != std::string::npos; at = path.find('/', at + 1))
	{
		if (mkdir(path.substr(0, at).c_str(), 0777) != 0 && errno != EEXIST)
		{
			return false;
		}
	}
	return true;
}

} // namespace

WebPickedMount WebMountPickedFiles(const char *mountPoint)
{
	char *list = attachPickedFiles(&g_request);
	if (list == nullptr)
	{
		return WebPickedMount::NotPicked;
	}
	auto owned = std::make_unique<PickedBackend>();
	PickedBackend *picked = owned.get();
	// The C API names the same backend with its own pointer type.
	backend_t backend = reinterpret_cast<backend_t>(wasmfs::wasmFS.addBackend(std::move(owned)));
	if (wasmfs_create_directory(mountPoint, 0777, backend) != 0)
	{
		fprintf(stderr, "The picked folders cannot be mounted at %s\n", mountPoint);
		free(list);
		return WebPickedMount::Failed;
	}
	WebPickedMount result = WebPickedMount::Mounted;
	uint32_t index = 0;
	for (char *line = list; *line != '\0'; ++index)
	{
		char *end = strchr(line, '\n');
		if (end != nullptr)
		{
			*end = '\0';
		}
		char *tab = strchr(line, '\t');
		if (tab != nullptr)
		{
			*tab = '\0';
			const std::string path = std::string(mountPoint) + "/" + (tab + 1);
			picked->creatingPicked = true;
			picked->pickedIndex = index;
			picked->pickedSize = off_t(strtoull(line, nullptr, 10));
			const int fd = makeParents(path) ? wasmfs_create_file(path.c_str(), 0555, backend) : -1;
			picked->creatingPicked = false;
			if (fd >= 0)
			{
				close(fd);
			}
			else
			{
				fprintf(stderr, "The picked file %s cannot be mounted\n", path.c_str());
				result = WebPickedMount::Failed;
			}
		}
		if (end == nullptr)
		{
			break;
		}
		line = end + 1;
	}
	free(list);
	return result;
}
