i am making a http server in c - 04/21/2026

status: incomplete, paused mid-build

done so far: raw tcp server, http/1.1 parser, routing, keep-alive, kqueue event loop (macos)

left to do:
- linux epoll event loop backend
- dockerized linux test env to verify the epoll path
- sqlite-backed chat protocol (users, rooms, messages)
- e2e encryption w libsodium (x25519 + chacha20-poly1305)
- ncurses tui client
- vps deployment
