#!/bin/bash
# Quick test - Start server and one client automatically

echo "=== Quick Test - PacmanIST Server ==="

# Clean up
rm -f /tmp/pacmanist_* /tmp/*_request /tmp/*_notification 2>/dev/null

# Start server in background
echo "Starting server..."
./bin/PacmanistServer data 2 > server.log 2>&1 &
SERVER_PID=$!
sleep 2

echo "Server PID: $SERVER_PID"
echo ""
echo "Starting client..."
sleep 1

# Start client
./bin/PacmanistClient test_client /tmp/pacmanist_register

# Cleanup when client exits
echo ""
echo "Stopping server..."
kill $SERVER_PID 2>/dev/null
wait $SERVER_PID 2>/dev/null

echo "Cleaning up..."
rm -f /tmp/pacmanist_* /tmp/*_request /tmp/*_notification 2>/dev/null

echo "Done."
