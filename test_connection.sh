#!/bin/bash

echo "=================================="
echo "  Teste de Conexão Cliente-Servidor"
echo "=================================="
echo ""

# Test connection with timeout
echo "Testando conexão do cliente..."
timeout 5 ./bin/PacmanistClient test_client1 /tmp/pacmanist_register data/1.p < /dev/null > client1.log 2>&1 &
CLIENT_PID=$!

sleep 2

# Check if client connected
if ps -p $CLIENT_PID > /dev/null 2>&1; then
    echo "✓ Cliente conectado com sucesso (PID: $CLIENT_PID)"
    
    # Check pipes created
    if [ -p /tmp/test_client1_req ] && [ -p /tmp/test_client1_notif ]; then
        echo "✓ Pipes do cliente criados:"
        ls -la /tmp/test_client1_* 2>/dev/null
    else
        echo "✗ Pipes não foram criados"
    fi
    
    # Check server log
    echo ""
    echo "Log do servidor:"
    tail -10 server.log 2>/dev/null || echo "(sem log)"
    
    echo ""
    echo "Esperando 3 segundos para o jogo processar..."
    sleep 3
    
    # Kill client
    kill $CLIENT_PID 2>/dev/null
    wait $CLIENT_PID 2>/dev/null
    
    echo ""
    echo "Log do cliente:"
    tail -20 client1.log 2>/dev/null || echo "(sem log)"
else
    echo "✗ Cliente não conseguiu conectar"
    echo ""
    echo "Log do cliente:"
    cat client1.log 2>/dev/null || echo "(sem log)"
fi

echo ""
echo "=================================="
echo "  Teste concluído"
echo "=================================="
