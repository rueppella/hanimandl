#!/bin/sh
set -eu

FILE=

while [ $# -gt 0 ]; do
  case "$1" in
    --file)
      FILE=${2-}
      shift 2
      ;;
    *)
      echo "Aufruf: hash.sh --file DATEI" >&2
      exit 2
      ;;
  esac
done

if [ -z "$FILE" ]; then
  echo "Aufruf: hash.sh --file DATEI" >&2
  exit 2
fi

if [ ! -f "$FILE" ]; then
  echo "Datei fehlt: $FILE" >&2
  exit 2
fi

SIZE=$(wc -c < "$FILE" | tr -d ' ')
HASH=$(openssl dgst -sha256 -r "$FILE" | cut -c1-64)

printf '"size": %s,\n"sha256": "%s"\n' "$SIZE" "$HASH"
