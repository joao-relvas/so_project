#!/bin/bash
# Debug helper - mostra informações úteis sobre o servidor

echo "=========================================="
echo "PacmanIST Server - Debug Information"
echo "=========================================="
echo ""

# Procurar processo do servidor
SERVER_PIDS=$(pgrep -f PacmanistServer)

if [ -z "$SERVER_PIDS" ]; then
    echo "⚠ Nenhum servidor PacmanistServer em execução"
    echo ""
    echo "Para iniciar:"
    echo "  ./bin/PacmanistServer data 5 /tmp/pacmanist_register"
else
    echo "✓ Servidor(es) em execução:"
    for PID in $SERVER_PIDS; do
        echo "  PID: $PID"
        
        # Mostrar comando completo
        CMD=$(ps -p $PID -o args --no-headers)
        echo "  Comando: $CMD"
        
        # Contar threads
        THREADS=$(ps -p $PID -L --no-headers | wc -l)
        echo "  Threads: $THREADS"
        
        echo ""
        echo "  Para enviar SIGUSR1:"
        echo "    kill -SIGUSR1 $PID"
        echo ""
    done
fi

# Procurar clientes
CLIENT_PIDS=$(pgrep -f PacmanistClient)
CLIENT_COUNT=$(echo "$CLIENT_PIDS" | grep -c '^' 2>/dev/null || echo 0)

echo "=========================================="
echo "Clientes conectados: $CLIENT_COUNT"
echo "=========================================="

if [ -n "$CLIENT_PIDS" ]; then
    for PID in $CLIENT_PIDS; do
        echo "  Cliente PID: $PID"
    done
fi

echo ""
echo "=========================================="
echo "Ficheiro de top 5 clientes"
echo "=========================================="

if [ -f "top5_clients.txt" ]; then
    echo "✓ Ficheiro existe (última modificação: $(stat -c %y top5_clients.txt))"
    echo ""
    cat top5_clients.txt
else
    echo "⚠ Ficheiro não existe ainda"
    echo ""
    echo "Para gerar, envie SIGUSR1 ao servidor:"
    if [ -n "$SERVER_PIDS" ]; then
        FIRST_PID=$(echo "$SERVER_PIDS" | head -1)
        echo "  kill -SIGUSR1 $FIRST_PID"
    fi
fi

echo ""
echo "=========================================="
echo "Pipes do sistema"
echo "=========================================="
ls -lh /tmp/pacmanist_* 2>/dev/null || echo "  Nenhum pipe encontrado"

echo ""
echo "=========================================="
