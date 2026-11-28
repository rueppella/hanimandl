#!/bin/sh
set -eu

if [ ! -f /certs/server.crt ] || [ ! -f /certs/server.key ] || [ ! -f /certs/intermediate.crt ]; then
  echo "Zertifikatsdateien fehlen. Erwartet werden /certs/server.crt, /certs/server.key und /certs/intermediate.crt." >&2
  exit 1
fi

{
  cat /certs/server.crt
  echo
  cat /certs/intermediate.crt
  echo
} > /tmp/fullchain.crt

exec nginx -g 'daemon off;'
