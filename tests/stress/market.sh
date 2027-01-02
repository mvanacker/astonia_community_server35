#!/usr/bin/env bash
# The market (docs/marketplace.md) with real servers and a real MariaDB: six
# players trade in three areas at once and come and go, while area servers are
# killed and connections to the database cut. In the end every coin and every
# unit of silver must be there, and no server may have crashed by itself. Takes about a minute after the build.
#
# Usage: tests/stress/market.sh [seconds]   (from anywhere, default 60)
#        KEEP=1 tests/stress/market.sh      (leave the stack running)
#        SEED=7 tests/stress/market.sh      (the same choices again, though not the same moments)
#        STRESS_ADDRESS=127.0.0.20 tests/stress/market.sh  (another address, if somebody has 127.0.0.17)
# It has a compose project of its own and touches no other server.
set -euo pipefail

export MSYS_NO_PATHCONV=1
cd "$(dirname "$0")"

export STRESS_ADDRESS=${STRESS_ADDRESS:-127.0.0.17}
PROJECT=${STRESS_PROJECT:-astonia-market-stress}
COMPOSE="docker compose -p $PROJECT -f docker-compose.yml"
PYTHON=$(command -v python3 || command -v python)

cleanup() {
    status=$?
    [ "$status" -eq 0 ] || $COMPOSE logs --tail 40 server || true
    [ -n "${KEEP:-}" ] || $COMPOSE down -v --remove-orphans --rmi local >/dev/null 2>&1 || true
    exit "$status"
}
trap cleanup EXIT

$COMPOSE down -v --remove-orphans >/dev/null 2>&1 || true
$COMPOSE up -d --build --wait

n=0
for name in Markta Marktb Marktc Marktd Markte Marktf; do
    n=$((n + 1))
    $COMPOSE exec -T server /entrypoint.sh create_account "stress$n@test.invalid" stresspass1 >/dev/null
    $COMPOSE exec -T server /entrypoint.sh create_character "$n" "$name" MWG >/dev/null
done

PYTHONPATH=../smoke STRESS_COMPOSE="$COMPOSE" "$PYTHON" market_stress.py "$STRESS_ADDRESS" stresspass1 "${1:-60}" "${SEED:-}"
