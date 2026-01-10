#!/bin/bash
# Script para testar o Exercício 2 - SIGUSR1

echo "====================================="
echo "Teste do Exercício 2 - SIGUSR1"
echo "====================================="
echo ""

# Inicia o servidor em background
echo "1. Iniciando o servidor..."
./bin/PacmanistServer data 5 /tmp/pacmanist_register &
SERVER_PID=$!
sleep 2

echo "   Servidor iniciado com PID: $SERVER_PID"
echo ""

# Inicia alguns clientes
echo "2. Iniciando clientes de teste..."
./bin/PacmanistClient /tmp/pacmanist_register &
CLIENT1_PID=$!
sleep 1

./bin/PacmanistClient /tmp/pacmanist_register &
CLIENT2_PID=$!
sleep 1

./bin/PacmanistClient /tmp/pacmanist_register &
CLIENT3_PID=$!
sleep 2

echo "   Clientes iniciados"
echo ""

# Enviar SIGUSR1 para o servidor
echo "3. Enviando SIGUSR1 para o servidor (PID: $SERVER_PID)..."
kill -SIGUSR1 $SERVER_PID
sleep 2

# Verificar se o ficheiro foi criado
echo ""
echo "4. Verificando se o ficheiro top5_clients.txt foi criado..."
if [ -f "top5_clients.txt" ]; then
    echo "   ✓ Ficheiro criado com sucesso!"
    echo ""
    echo "====================================="
    echo "Conteúdo do ficheiro:"
    echo "====================================="
    cat top5_clients.txt
    echo "====================================="
else
    echo "   ✗ Ficheiro não foi criado"
fi

echo ""
echo "5. Limpeza: terminando processos..."
# Limpar processos
kill $CLIENT1_PID $CLIENT2_PID $CLIENT3_PID $SERVER_PID 2>/dev/null
wait 2>/dev/null

echo ""
echo "Teste concluído!"
