#!/bin/sh
set -eu

git rev-parse --verify --quiet 'HEAD^2^{commit}' >/dev/null || {
    echo "HEAD must be a pull request merge commit with both parents fetched." >&2
    exit 1
}

status=0
git diff --quiet --no-renames 'HEAD^1' HEAD -- \
    . \
    ':(exclude,top,glob)docs/**' \
    ':(exclude,top,glob)*.md' \
    ':(exclude,top,glob)LICENSE' \
    ':(exclude,top,glob)NOTICE' || status=$?

case "$status" in
    0) echo "docs_only=true" ;;
    1) echo "docs_only=false" ;;
    *) echo "git diff failed with exit code $status." >&2; exit "$status" ;;
esac
