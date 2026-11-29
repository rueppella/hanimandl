#!/bin/sh
set -eu

if [ "${1-}" = "hash" ]; then
  shift
  exec /hash.sh "$@"
fi

if [ "${1-}" = "sign" ]; then
  shift
fi

exec /sign.sh "$@"
