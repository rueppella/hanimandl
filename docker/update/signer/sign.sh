#!/bin/sh
set -eu

FILE=
KEY=

while [ $# -gt 0 ]; do
  case "$1" in
    --file)
      FILE=${2-}
      shift 2
      ;;
    --key)
      KEY=${2-}
      shift 2
      ;;
    *)
      echo "Aufruf: sign.sh --file DATEI --key SCHLUESSEL" >&2
      exit 2
      ;;
  esac
done

if [ -z "$FILE" ] || [ -z "$KEY" ]; then
  echo "Aufruf: sign.sh --file DATEI --key SCHLUESSEL" >&2
  exit 2
fi

if [ ! -f "$FILE" ]; then
  echo "Datei fehlt: $FILE" >&2
  exit 2
fi

if [ ! -f "$KEY" ]; then
  echo "Schluesseldatei fehlt: $KEY" >&2
  exit 2
fi

case "$KEY" in
  /hanimandl | /hanimandl/*)
    echo "Der Schluessel darf nicht im Firmware-Ordner liegen." >&2
    exit 2
    ;;
esac

if [ "$KEY" = "$FILE" ]; then
  echo "Schluessel und Datei muessen verschieden sein." >&2
  exit 2
fi

umask 022
openssl dgst -sha256 -sign "$KEY" -out "${FILE}.sig" "$FILE"
chmod 644 "${FILE}.sig"
