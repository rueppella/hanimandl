FROM alpine:3.21

RUN apk add --no-cache openssl

COPY sign.sh /sign.sh
RUN chmod 0555 /sign.sh

ENTRYPOINT ["/sign.sh"]
