#!/bin/sh
# Puts the web site online: branch gh-pages (GitHub Pages) = this folder (the welcome page and its pictures)
# plus one folder per web tool. Uses the committed files of the current branch, not the working copy.
#   tools/web/publish.sh [REMOTE]     default: eosr
# A new tool: add its folder below and its entry in index.html.
set -e
cd "$(git rev-parse --show-toplevel)"
remote=${1:-eosr}
tree=$( {
    git ls-tree HEAD:tools/web | grep -v '	publish.sh$'
    printf '040000 tree %s\t%s\n' "$(git rev-parse HEAD:tools/pixelshift/site)" pixelshift
} | git mktree)
git fetch -q "$remote" gh-pages
parent=$(git rev-parse FETCH_HEAD)
commit=$(git commit-tree "$tree" -p "$parent" -m "Web tools at $(git rev-parse --short HEAD)")
git ls-tree -r --name-only "$commit"
git push "$remote" "$commit:refs/heads/gh-pages"
