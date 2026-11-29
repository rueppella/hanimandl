FROM alpine:3.21

RUN apk add --no-cache openssl

COPY entry.sh /entry.sh
COPY sign.sh /sign.sh
COPY hash.sh /hash.sh
RUN chmod 0555 /entry.sh /sign.sh /hash.sh

ENTRYPOINT ["/entry.sh"]
