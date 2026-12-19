# Web client previews

CI uploads the web client of each pull request and release to a preview site, so testers open it in Chrome or Edge
without a local server. The site is a Cloudflare Worker, `GenOnline/web/preview/worker.js`, that serves an R2 bucket
with the cross-origin headers the game needs and relays replays from the match data storage like `serve.py`.

| Folder | Uploaded by | Changes |
| --- | --- | --- |
| `pr/<number>/` | GenOnline CI, for pull requests from branches of this repository | with each push |
| `v<version>/` | GenOnline Web Release, for each pushed `v` tag | never |
| `latest/` | GenOnline Web Release, for a tag without a `-` suffix | with each release |

All folders share one site, so the game folders a tester imports there serve every preview. Pull requests from forks
get no preview, because their CI runs without the repository secrets.

A pull request gets the link as a `web-preview` pull request artifact and in a comment that each push updates.
Pull request artifacts are in public preview, so a viewer sees the Artifacts tab only after turning on Pull Request
Artifacts under Feature Preview on github.com.

## Set up

1. In a Cloudflare account, create an R2 bucket named `genonline-web-previews`.
2. Add a lifecycle rule to the bucket that deletes objects with the prefix `pr/` 30 days after upload.
3. Create an API token with the Workers Scripts Edit and Workers R2 Storage Edit permissions for the account.
4. Add two secrets to the repository: `CLOUDFLARE_API_TOKEN` with the token and `CLOUDFLARE_ACCOUNT_ID` with the
   account ID.
5. Optionally set the repository variable `WEB_PREVIEW_URL` to a custom domain of the Worker. Without it the links use
   the `workers.dev` address that the deploy prints.

Without the secrets the preview jobs end with a notice and CI stays green.

Each preview run deploys the Worker from the branch it builds, so a change to the Worker reaches the site with the next
preview. The data pack of the build ships in `data/` next to the page, and the page reads it in place of the pack in
the picked Zero Hour folder.
