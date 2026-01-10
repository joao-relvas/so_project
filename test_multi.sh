#!/bin/bash

# Test script for PacmanIST server/client
echo "==================================="
echo "  PacmanIST Test Script"
echo "==================================="

# Kill any existing processes
echo "Cleaning up any existing processes..."
pkill -9 PacmanistServer 2>/dev/null
pkill -9 PacmanistClient 2>/dev/null
sleep 1

# Clean up any existing pipes
echo "Cleaning up pipes..."
rm -f /tmp/pacmanist_* 2>/dev/null
rm -f /tmp/*_req /tmp/*_notif 2>/dev/null

# Start server
echo ""
echo "Starting server..."
./bin/PacmanistServer data 5 /tmp/pacmanist_register &
SERVER_PID=$!
echo "Server PID: $SERVER_PID"
sleep 2

# Check if server is running
if ! ps -p $SERVER_PID > /dev/null; then
    echo "ERROR: Server failed to start!"
    exit 1
fi

echo "Server started successfully!"
echo ""
echo "You can now start clients manually with:"
echo "  ./bin/PacmanistClient <client_id> /tmp/pacmanist_register <pacman_file>"
echo ""
echo "Example:"
echo "  ./bin/PacmanistClient client1 /tmp/pacmanist_register data/1.p"
echo ""
echo "Press Ctrl+C to stop the server"
echo ""

# Wait for server
wait $SERVER_PID
