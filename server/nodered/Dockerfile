FROM nodered/node-red:4.0

# Dashboard 2.0 and SQLite nodes used by data/flows.json
RUN npm install --no-audit --no-fund --omit=dev \
    @flowfuse/node-red-dashboard@1 \
    node-red-node-sqlite@1
