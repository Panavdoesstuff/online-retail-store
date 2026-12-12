# Installation guide

## What you need

- A Mac or Linux computer
- Docker with Docker Compose: [OrbStack](https://orbstack.dev) or Docker Desktop on a Mac, or Docker Engine on Linux
- An internet connection the first time, to download Ubuntu and MySQL
- Port 8080 free

You don't need to install a C compiler, Apache or MySQL. They run inside the containers.

## Install

1. Start Docker (open OrbStack or Docker Desktop).
2. Open a terminal in the project folder and run:

   ```bash
   ./setup.sh
   ```

   This creates `.env` with random passwords, compiles the C programs, creates the database with sample products and
   starts the store. The first run takes a few minutes.
3. Open <http://localhost:8080>.
4. To log in as admin, use the `ADMIN_EMAIL` and `ADMIN_PASSWORD` in `.env`. It is a hidden file, so show it with:

   ```bash
   cat .env
   ```

Keep `.env` private. Git is set up to ignore it.

## Everyday commands

| Task | Command |
|---|---|
| Start the store, or rebuild it after a code change | `./setup.sh` |
| Stop it and keep the data | `docker compose down` |
| Check that all three parts are running | `docker compose ps` |
| Read the logs | `docker compose logs web orderd db` |
| Run the tests (needs Python 3) | `./tests/run.sh` |

## Start over

This permanently deletes all accounts, products and orders, then creates a new store:

```bash
docker compose down -v
./setup.sh
```

## Problems

| Problem | Fix |
|---|---|
| "Cannot connect to the Docker daemon" or "failed to connect to the docker API" | Start OrbStack or Docker Desktop, then run `./setup.sh` again |
| "port is already allocated" or "address already in use" | Use another port: `PORT=8081 ./setup.sh`, then open <http://localhost:8081> |
| Orders stay on "Placed" | Run `docker compose up -d orderd`. Waiting orders are processed within about 10 seconds |
| "Access denied" in the logs after deleting `.env` | The database still has the old passwords. Put the old `.env` back, or start over as shown above |
| The admin password in `.env` doesn't work | It is only read when the admin account is first created. Use the original one, or start over |
