#!/bin/bash

echo "=========================================="
echo "  Teste de Múltiplos Clientes Simultâneos"
echo "=========================================="
echo ""

# Start multiple clients
echo "Iniciando 3 clientes simultaneamente..."
echo ""

timeout 5 ./bin/PacmanistClient cliente_A /tmp/pacmanist_register data/1.p < /dev/null > clientA.log 2>&1 &
PID_A=$!
echo "Cliente A iniciado (PID: $PID_A)"
sleep 0.5

timeout 5 ./bin/PacmanistClient cliente_B /tmp/pacmanist_register data/1.p < /dev/null > clientB.log 2>&1 &
PID_B=$!
echo "Cliente B iniciado (PID: $PID_B)"
sleep 0.5

timeout 5 ./bin/PacmanistClient cliente_C /tmp/pacmanist_register data/1.p < /dev/null > clientC.log 2>&1 &
PID_C=$!
echo "Cliente C iniciado (PID: $PID_C)"

echo ""
echo "Aguardando conexões..."
sleep 2

# Check how many are running
RUNNING=0
if ps -p $PID_A > /dev/null 2>&1; then
    echo "✓ Cliente A: CONECTADO"
    RUNNING=$((RUNNING + 1))
else
    echo "✗ Cliente A: Desconectado"
fi

if ps -p $PID_B > /dev/null 2>&1; then
    echo "✓ Cliente B: CONECTADO"
    RUNNING=$((RUNNING + 1))
else
    echo "✗ Cliente B: Desconectado"
fi

if ps -p $PID_C > /dev/null 2>&1; then
    echo "✓ Cliente C: CONECTADO"
    RUNNING=$((RUNNING + 1))
else
    echo "✗ Cliente C: Desconectado"
fi

echo ""
echo "Total de clientes conectados: $RUNNING/3"

# Check pipes
echo ""
echo "Pipes criados:"
ls -la /tmp/cliente_* 2>/dev/null | grep -E "_(req|notif)$" || echo "(nenhum)"

echo ""
echo "Aguardando 3 segundos de jogo..."
sleep 3

# Cleanup
echo ""
echo "Encerrando clientes..."
kill $PID_A $PID_B $PID_C 2>/dev/null
wait 2>/dev/null

echo ""
echo "=========================================="
echo "Logs dos clientes:"
echo "=========================================="
echo ""
echo "--- Cliente A ---"
tail -5 clientA.log 2>/dev/null || echo "(sem log)"
echo ""
echo "--- Cliente B ---"
tail -5 clientB.log 2>/dev/null || echo "(sem log)"
echo ""
echo "--- Cliente C ---"
tail -5 clientC.log 2>/dev/null || echo "(sem log)"

echo ""
echo "=========================================="
echo "  Teste de múltiplos clientes concluído"
echo "=========================================="
