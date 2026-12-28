FROM node:22-alpine
WORKDIR /app
COPY package*.json ./
RUN npm ci --omit=dev
COPY . .
# the 24 hours of readings; the app user must be able to write them
RUN mkdir -p data && chown node data
USER node
EXPOSE 8080
CMD ["node", "server.js"]
