# DPI_Project
A decentralized Peer-to-Peer-Chat, which runs over the TOR-Network. Every participant operates their own hidden service (.onion) and a local webserver, which serves the graphical interface for the chat application.

## Running with Docker (Recommended)

The easiest way to run the application is using Docker. We provide scripts to start the chat client with all dependencies configured.

- **Start a single instance:** Run `./run.sh` (or `run.bat` on Windows). It will build the container, start the service, wait for the web interface to be ready, and open your browser at `http://localhost:8080`. Your hostname (.onion address) will be generated and saved in `docker/data/hostname`.
- **Start two instances (for local testing):** Run `./run2.sh` (or `run2.bat` on Windows). It will start two isolated instances on ports 8080 and 8081, so you can test the chat locally.

Press `Ctrl+C` to stop the containers.

## Manual Setup

### Requirements
Every participant needs TOR, libwebsockets, a C-Compiler, make, and pkg-config.

### Build
Running `make` creates the program `server`, which is the compiled C backend. It handles two local tasks: It serves the web interface (index.html, style.css, app.js) from the `web/` folder to the browser, and keeps a persistent WebSocket connection open between the browser and backend for exchanging chat messages. It listens on `localhost:8080` and runs until stopped with `Ctrl-C`. The server only handles the local browser to backend connection.

### Building Hidden service for TOR
First create the data folder (`mkdir -p tor_data`), then execute `tor -f ./torrc` in the project folder. Wait until `Bootstrapped 100%` appears, after that, the `tor_data` folder will contain your `hostname` (your `.onion` address, share this with your chat partner) along with the public and private keys that define your identity in the Tor network. NEVER share or commit the private key.