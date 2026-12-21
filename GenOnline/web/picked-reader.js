// Reads the picked game files for the game in place, see WebPickedFiles.cpp. Only a worker can read a File synchronously.
const STATE = 0, FILE = 1, OFFSET_LOW = 2, OFFSET_HIGH = 3, LENGTH = 4, BUFFER = 5, RESULT = 6;
const CHUNK = 16 * 1024 * 1024;
// The WASI errno the game sees for a failed read.
const EIO = 29;

onmessage = (event) => {
	const { memory, request, files, paths } = event.data;
	const reader = new FileReaderSync();
	const at = request >> 2;
	for (;;) {
		Atomics.wait(new Int32Array(memory.buffer), at + STATE, 0);
		// The memory can grow between reads, so each read takes new views of it.
		const words = new Int32Array(memory.buffer);
		if (Atomics.load(words, at + STATE) !== 1) {
			continue;
		}
		const offset = (words[at + OFFSET_LOW] >>> 0) + (words[at + OFFSET_HIGH] >>> 0) * 2 ** 32;
		const length = words[at + LENGTH] >>> 0;
		const buffer = words[at + BUFFER] >>> 0;
		let result = 0;
		const index = words[at + FILE] >>> 0;
		try {
			const file = files[index];
			while (result < length) {
				const end = offset + result + Math.min(CHUNK, length - result);
				const bytes = new Uint8Array(reader.readAsArrayBuffer(file.slice(offset + result, end)));
				if (bytes.length === 0) {
					break;
				}
				new Uint8Array(memory.buffer).set(bytes, buffer + result);
				result += bytes.length;
			}
			// The game never asks past the size seen at the pick, so a short read means the file shrank.
			if (result < length) {
				throw new Error('the file is shorter than when it was chosen');
			}
		} catch (error) {
			// Chrome refuses to read a file that changed on disk after the pick, or one that lost its permission.
			postMessage({ error: 'Reading the picked file ' + (paths ? paths[index] : index) + ' failed: ' + error });
			result = -EIO;
		}
		const answer = new Int32Array(memory.buffer);
		Atomics.store(answer, at + RESULT, result);
		Atomics.store(answer, at + STATE, 2);
		Atomics.notify(answer, at + STATE);
	}
};
