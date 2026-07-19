# DPI_Project
A decentrelized Peer-to-Peer-Chat, which runs over the TOR-Network. Every participant operates his own hidden service (.onion) and a local webserver, who shows the Graphical interface for the chat application.

# Requirements
Every participant needs TOR, libwebsockets, C-Compiler, make and pkg-config.


# Build

make creates the programm server, which is the compiled C backend. It handles to local tasks: It serves the web interface (index.html, style.css, app.js) from the Web/ folder to the browser, and keeps a persistent WebSocket connection open between browser and backend for exchanging chat messages. It listens on localhost:8080 and runs until stopped with Ctrl-C. The server only handles the local browser to backend connection. 

# Building Hidden service for TOR

First create folder (mkdir -p tor_data), then execute tor -f ./torrc in the DPI_Project folder. Wait until Bootstrapped 100% appears, after that, the tor_data folder will contain your hostname (your .onion address, share this with your chat partner) along with the public and private keys that define your identity in the Tor network. NEVER share or commit the private key.