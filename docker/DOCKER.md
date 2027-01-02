# Astonia 3.5 Community Server - Docker Deployment

## Image Variants

| Tag | Size | Description |
|-----|------|-------------|
| `astoniacommunity/astonia_server_35:latest` | ~296MB | Includes default zones - ready to play |
| `astoniacommunity/astonia_server_35:base` | ~180MB | No zones - for custom zone development |
| `astoniacommunity/astonia_server_35:builder` | ~649MB | Build environment - for code customization |

## Quick Start

### Using Docker Compose (Recommended)

```bash
# Clone the repository
git clone https://github.com/AstoniaCommunity/astonia_community_server35
cd astonia_community_server35

# Start the server (builds image if needed)
docker compose up -d

# View logs
docker compose logs -f server

# Create an account and character
docker exec astonia-server /entrypoint.sh create_account your@email.com yourpassword
docker exec astonia-server /entrypoint.sh create_character 1 YourCharName MWG
```

### Using Pre-built Image

```bash
# Create a docker-compose.yml:
cat > docker-compose.yml << 'EOF'
version: '3.8'

services:
  db:
    image: mariadb:10.11
    container_name: astonia-db
    restart: unless-stopped
    environment:
      MYSQL_ROOT_PASSWORD: astonia
      MYSQL_DATABASE: merc35
    volumes:
      - astonia-db-data:/var/lib/mysql
    healthcheck:
      test: ["CMD", "healthcheck.sh", "--connect", "--innodb_initialized"]
      interval: 10s
      timeout: 5s
      retries: 5
      start_period: 30s

  server:
    image: astoniacommunity/astonia_server_35:latest
    container_name: astonia-server
    restart: unless-stopped
    depends_on:
      db:
        condition: service_healthy
    environment:
      AS35_DBHOST: db
      AS35_DBUSER: root
      AS35_DBPASS: astonia
      AS35_DBNAME: merc35
    ports:
      - "8080-8090:8080-8090"
      - "27584-27620:27584-27620"

volumes:
  astonia-db-data:
EOF

# Start
docker compose up -d
```

## Play server beside the test server

`docker/play.yml` is a second stack (`astonia-play`) to play on while the smoke stack is used for tests. It has its own named database volume, an image named after the commit it was built from (`astonia-play-server:<commit>`) and the address 127.0.0.2; the smoke stack keeps to 127.0.0.1. Both use the same port numbers, because the client follows area redirects to the area servers' own ports. That works because the client ignores the address in `SV_SERVER` and `EXT_SV_AREA` and stays on the host it logged in to. Both are reachable from this computer only.

It is installed, updated, backed up and rolled back by `tools/deploy_play.sh` in the client repo (astonia4_unreal), see its README. Don't run `docker compose down -v` on it: that deletes the characters.

## Configuration

### Environment Variables

| Variable | Default | Description |
|----------|---------|-------------|
| `AS35_DBHOST` | `db` | MySQL/MariaDB hostname |
| `AS35_DBUSER` | `root` | Database username |
| `AS35_DBPASS` | `astonia` | Database password |
| `AS35_DBNAME` | `merc35` | Database name |
| `AS35_CHATHOST` | `localhost` | Chat server hostname |
| `AS35_MIN_CLIENT_VERSION` | `3` | Clients with an older protocol version are refused at login with a "please update" message |
| `AS35_DENSE_PENTS` | `1` | `1`: groups of weaker demons at every pentagram, `0`: 3.5's one demon with 3.5's rules (`docs/pentagram_quest.md`). A god can change it for one area with `/pents dense` and `/pents old` |
| `AS35_PARTY_PENTS` | `1` | `1`: a pentagram calls more groups of demons when a party touches it, `0`: one for everybody (`docs/pentagram_quest.md`). A god can change it for one area with `/pents party 1` and `/pents party 0` |
| `AS35_LORD_ATTACKS` | `1` | `1`: demon lords mark the ground for big attacks, `0`: they only strike (`docs/pentagram_quest.md`). A god can change it for one area with `/lords mark` and `/lords plain` |
| `AS35_HELL_PENTS` | `0` | `1`: the door in Brannington leads to the pentagrams of Hell and governors send there, `0`: it is shut (`docs/hell.md`) |
| `AS35_MIRROR_CAP` | `200` | Players in an area mirror before arrivals go to the next running mirror (mirror 1 fills first) |
| `AS35_CLASS_PICKS` | `0` | 1: warriors and mages choose 2 of 4 class skills, a Seyan'Du 2 of each side (`docs/classes.md`). The same for every area server |
| `AS35_CRAFTS` | `0` | 1: crafts for the whole account instead of 3.5's professions, and the staff bonus (`docs/crafts.md`). A god can change it for one area with `/crafts on` and `/crafts off`. The same for every area server |
| `AS35_HARDCORE` | `0` | 1: new characters may become hardcore: 25 times the loss at death, no saves, 35% more exp from everything and better luck with rare finds (`docs/hardcore.md`). The same for every area server |
| `AS35_NO_SKILL_LIMIT` | `0` | 1: raised skills of arch characters go to 120 instead of 100, items don't end at +20, large skill differences count in proportion, and stones, orbs and items have a strength but no complexity (`docs/skill-limit.md`). The same for every area server |

### Ports

| Port Range | Description |
|------------|-------------|
| `8080-8090` | Game area servers |
| `27584-27620` | Additional game area servers |
| `5554` | Chat server (internal, not exposed by default) |

## Commands

```bash
# Start server
docker compose up -d

# Stop server
docker compose down

# View logs
docker compose logs -f server

# Create account
docker exec astonia-server /entrypoint.sh create_account <email> <password>

# Create character
# Classes: MWG = Mage/Warrior/God hybrid
docker exec astonia-server /entrypoint.sh create_character <account_id> <name> <class>

# Access shell
docker exec -it astonia-server bash

# Reinitialize database (WARNING: destroys data)
docker compose down -v
docker compose up -d
```

## Connecting with a Client

Use the Astonia client (moac) to connect:

```bash
bin/moac -u<CharacterName> -p<password> -d<server_ip> -v35
```

## Architecture

The Docker container runs multiple processes:
- 1x `chatserver` - Handles in-game chat
- ~30x `server35` - One per game area/zone

All processes are managed by the entrypoint script and will be gracefully 
shutdown when the container stops.

## Code Customization (Builder Image)

For modifying the server code without setting up a local build environment:

```bash
# Pull the builder image
docker pull astoniacommunity/astonia_server_35:builder

# Run interactively with your modified source mounted
docker run -it --rm \
  -v $(pwd):/build \
  astoniacommunity/astonia_server_35:builder

# Inside the container:
make clean && make -j$(nproc)

# The compiled binaries are now in your local directory
```

### Building a Custom Image

Create a simple Dockerfile that uses the builder:

```dockerfile
# Build custom server
FROM astoniacommunity/astonia_server_35:builder AS builder
WORKDIR /build
# Source is already there, or mount/copy your modified version
RUN make clean && make -j$(nproc)

# Create runtime image
FROM astoniacommunity/astonia_server_35:base
COPY --from=builder /build/server35 /server/
COPY --from=builder /build/chatserver /server/
COPY --from=builder /build/runtime/ /server/runtime/
# Add your custom zones
COPY ./my-zones/ /server/zones/
```

Build and run:
```bash
docker build -t my-custom-astonia .
docker compose up -d  # with your custom image
```

## Custom Zone Development

For custom zone development, use the `base` image and mount your zones:

```yaml
# docker-compose.yml for custom zones
version: '3.8'

services:
  db:
    image: mariadb:10.11
    environment:
      MYSQL_ROOT_PASSWORD: astonia
      MYSQL_DATABASE: merc35
    volumes:
      - astonia-db-data:/var/lib/mysql
    healthcheck:
      test: ["CMD", "healthcheck.sh", "--connect", "--innodb_initialized"]
      interval: 10s
      timeout: 5s
      retries: 5
      start_period: 30s

  server:
    image: astoniacommunity/astonia_server_35:base
    depends_on:
      db:
        condition: service_healthy
    environment:
      AS35_DBHOST: db
      AS35_DBUSER: root
      AS35_DBPASS: astonia
      AS35_DBNAME: merc35
    ports:
      - "8080-8090:8080-8090"
      - "27584-27620:27584-27620"
    volumes:
      # Mount your custom zones folder
      - ./my-zones:/server/zones

volumes:
  astonia-db-data:
```

Your `my-zones` folder should have the same structure as the default zones:
```
my-zones/
  generic/
    weapons.itm  (generated, copy from default)
    armor.itm    (generated, copy from default)
    *.itm, *.map, etc.
  1/
  2/
  ...
  37/
```

## Building Locally

Run these from the repository root (the build needs `src/`, `zones/` and `install/`):

```bash
# Build all variants
docker build -f docker/Dockerfile -t astonia35:latest .                          # With zones (default)
docker build -f docker/Dockerfile -t astonia35:base --target runtime-base .      # Without zones
docker build -f docker/Dockerfile -t astonia35:builder --target builder .        # Build environment

# Or with docker compose
docker compose -f docker/docker-compose.yml build
```

## Security Notes

- Change the default database password in production
- Configure a firewall to restrict access to game ports
- The chat server port (5554) should not be exposed publicly
- Consider running behind a reverse proxy for additional security
