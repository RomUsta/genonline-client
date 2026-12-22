#!/usr/bin/env bash
# Usage: publish.sh <folder> <prefix>...

# The upload goes through the S3 API of R2 because a token that is limited to one bucket is refused by the REST API that Wrangler uses.
set -euo pipefail

folder=$1
shift
bucket=genonline-web-previews
: "${CLOUDFLARE_API_TOKEN:?}" "${CLOUDFLARE_ACCOUNT_ID:?}"

# The S3 access key of a Cloudflare API token is its id and the secret key is the SHA-256 digest of its value.
token_id=$(curl -fsS -H "Authorization: Bearer $CLOUDFLARE_API_TOKEN" \
	"https://api.cloudflare.com/client/v4/accounts/$CLOUDFLARE_ACCOUNT_ID/tokens/verify" | jq -r '.result.id')
export AWS_ACCESS_KEY_ID=$token_id
AWS_SECRET_ACCESS_KEY=$(printf '%s' "$CLOUDFLARE_API_TOKEN" | sha256sum | cut -d' ' -f1)
export AWS_SECRET_ACCESS_KEY
export AWS_DEFAULT_REGION=auto
# R2 does not accept every checksum that newer AWS CLI releases add by default.
export AWS_REQUEST_CHECKSUM_CALCULATION=when_required
export AWS_RESPONSE_CHECKSUM_VALIDATION=when_required
endpoint="https://$CLOUDFLARE_ACCOUNT_ID.r2.cloudflarestorage.com"

content_type() {
	case "$1" in
		*.html) echo 'text/html; charset=utf-8' ;;
		*.js) echo 'text/javascript; charset=utf-8' ;;
		*.wasm) echo 'application/wasm' ;;
		*.txt) echo 'text/plain; charset=utf-8' ;;
		*) echo 'application/octet-stream' ;;
	esac
}

# A tester can load the page during an upload, so each run uploads to its own folder and build.txt names it after the last file.
build=$1/$GITHUB_RUN_ID-$GITHUB_RUN_ATTEMPT

# serve.py runs the page locally and has no use on the preview site.
mapfile -t files < <(cd "$folder" && find . -type f ! -name serve.py | sed 's|^\./||' | sort)
for file in "${files[@]}"; do
	echo "Uploading $build/$file"
	aws s3 cp --only-show-errors --endpoint-url "$endpoint" --content-type "$(content_type "$file")" \
		"$folder/$file" "s3://$bucket/$build/$file"
done
for prefix in "$@"; do
	echo "Switching $prefix/ to $build/"
	printf '%s' "$build" | aws s3 cp --only-show-errors --endpoint-url "$endpoint" --content-type 'text/plain; charset=utf-8' \
		- "s3://$bucket/$prefix/build.txt"
done
