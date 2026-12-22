# Web client previews

CI uploads the web client of each pull request and release to a preview site, so testers open it in Chrome or Edge
without a local server. The site is a Cloudflare Worker, `GenOnline/web/preview/worker.js`, that serves an R2 bucket
with the cross-origin headers the game needs and relays replays from the match data storage like `serve.py`.

| Folder | Uploaded by | Changes |
| --- | --- | --- |
| `pr/<number>/` | GenOnline CI, for pull requests from branches of this repository | with each push |
| `v<version>/` | GenOnline Web Release, for each pushed `v` tag | when the release run is repeated |
| `latest/` | GenOnline Web Release, for the newest tag without a `-` suffix | with each release |

Each run uploads to a new folder inside, `<folder>/<run>-<attempt>/`. After the last file it writes that folder to
`build.txt`, and the Worker redirects the address in the table to it. A tester keeps the files of one build during an
upload, and a cancelled upload leaves the preview as it was. `latest/` holds only a `build.txt` that names the release.

All folders share one site, so the game folders a tester imports there serve every preview. Pull requests from forks
get no preview, because their CI runs without the repository secrets.

A pull request gets the link in a comment that each push updates.

## Set up

1. In a Cloudflare account, create an R2 bucket named `genonline-web-previews`.
2. Add a lifecycle rule to the bucket that deletes objects with the prefix `pr/` 30 days after upload.
3. Deploy the Worker once from `GenOnline/web/preview` with `npx wrangler deploy`, because the CI token below can
   update the Worker but cannot create it.
4. Under Manage Account, Account API Tokens, create an account API token with two policies:
   - Individual Workers Editor, scoped to the `genonline-web-previews` Worker, to deploy the Worker.
   - Workers R2 Storage Bucket Item Write, scoped to the `genonline-web-previews` bucket, to upload the previews.
     `publish.sh` uploads through the S3 API of R2 with keys derived from the token, because the REST API that
     Wrangler uses refuses a token that is limited to one bucket.
5. Add two secrets to the repository: `CLOUDFLARE_API_TOKEN` with the token and `CLOUDFLARE_ACCOUNT_ID` with the
   account ID.
6. Set the repository variable `WEB_PREVIEW_URL` to the address of the Worker, such as
   `https://genonline-web-previews.<subdomain>.workers.dev`, or to a custom domain of it. The token cannot read the
   `workers.dev` subdomain of the account, so the address the deploy prints is not always complete.

Without the secrets the preview jobs end with a notice and CI stays green.

Each preview run deploys the Worker from the branch it builds, so a change to the Worker reaches the site with the next
preview. The data pack of the build ships in `data/` next to the page, and the page reads it in place of the pack in
the picked Zero Hour folder. Play saves it into an imported copy.
