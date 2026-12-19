#!/usr/bin/env bash
# Uploads a staged web client folder to the preview bucket under each prefix given after the folder.
# Usage: publish.sh <folder> <prefix>...
set -euo pipefail

folder=$1
shift
bucket=genonline-web-previews
wrangler=(npx --yes wrangler@4.176.0)

content_type() {
	case "$1" in
		*.html) echo 'text/html; charset=utf-8' ;;
		*.js) echo 'text/javascript; charset=utf-8' ;;
		*.wasm) echo 'application/wasm' ;;
		*.txt) echo 'text/plain; charset=utf-8' ;;
		*) echo 'application/octet-stream' ;;
	esac
}

# serve.py runs the page locally and has no use on the preview site.
mapfile -t files < <(cd "$folder" && find . -type f ! -name serve.py | sed 's|^\./||' | sort)
for prefix in "$@"; do
	for file in "${files[@]}"; do
		echo "Uploading $prefix/$file"
		"${wrangler[@]}" r2 object put "$bucket/$prefix/$file" --remote --file "$folder/$file" --content-type "$(content_type "$file")"
	done
done
