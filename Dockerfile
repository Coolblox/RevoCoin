# RevoCoin explorer image.
#
# The explorer only needs the Node runtime and the source tree.  Mutating
# endpoints are disabled by default at runtime, so a public deployment cannot
# mine or submit transactions through the HTTP interface.  Set
# REVOCOIN_READ_ONLY=0 and REVOCOIN_PUBLIC=1 to run a block-only public relay.
FROM node:22-alpine

WORKDIR /app

COPY package.json ./
COPY src ./src

RUN mkdir -p /data && chown -R node:node /data

ENV HOST=0.0.0.0 \
    PORT=8080 \
    REVOCOIN_READ_ONLY=1 \
    REVOCOIN_DATA=/data/revocoin-node.json \
    NODE_ENV=production

USER node
VOLUME ["/data"]
EXPOSE 8080

HEALTHCHECK --interval=30s --timeout=5s --start-period=5s --retries=3 \
  CMD node -e "fetch('http://127.0.0.1:'+(process.env.PORT||8080)+'/health').then(r=>process.exit(r.ok?0:1)).catch(()=>process.exit(1))"

CMD ["node", "src/cli.js", "start"]
