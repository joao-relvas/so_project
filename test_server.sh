#!/bin/bash
# Test script for multi-session server

echo "=== PacmanIST Server Multi-Session Test ==="
echo ""

# Clean up any old pipes
rm -f /tmp/pacmanist_* /tmp/*_request /tmp/*_notification 2>/dev/null

# Check if data directory exists
if [ ! -d "data" ]; then
    echo "ERROR: data directory not found"
    exit 1
fi

# Check if required files exist
if [ ! -f "data/1.lvl" ]; then
    echo "ERROR: data/1.lvl not found"
    exit 1
fi

echo "Starting server with max_games=2..."
./bin/PacmanistServer data 2 &
SERVER_PID=$!

# Wait for server to start
sleep 2

echo "Server started with PID $SERVER_PID"
echo ""
echo "To test, open new terminals and run:"
echo "  ./bin/PacmanistClient client1 /tmp/pacmanist_register"
echo "  ./bin/PacmanistClient client2 /tmp/pacmanist_register"
echo ""
echo "Press Ctrl+C to stop the server"
echo ""

# Wait for user to stop
wait $SERVER_PID

echo ""
echo "Cleaning up..."
rm -f /tmp/pacmanist_* /tmp/*_request /tmp/*_notification 2>/dev/null
echo "Done."
