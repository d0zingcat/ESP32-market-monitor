#!/bin/sh
set -e
curl -fsS --unix-socket /var/run/docker.sock \
  -X POST "http://localhost/containers/mosquitto/restart?t=5" >/dev/null
echo "mosquitto restarted after cert deploy"
