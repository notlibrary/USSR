#!/bin/sh
# Read the installer's literal key=value file without interpreting it as shell code.
set -eu
env_file=$1
shift
PGPASSWORD=$(sed -n 's/^PGPASSWORD=//p' "$env_file")
NOVGOROD_BAN_KEY=$(sed -n 's/^NOVGOROD_BAN_KEY=//p' "$env_file")
NOVGOROD_ADMIN_HASH=$(sed -n 's/^NOVGOROD_ADMIN_HASH=//p' "$env_file")
USSR_KIEV=
export PGPASSWORD NOVGOROD_BAN_KEY NOVGOROD_ADMIN_HASH USSR_KIEV
exec "$@"
