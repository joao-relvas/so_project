# 🎮 Como Jogar PacmanIST

## Método 1: Jogo Rápido (Recomendado)

### Passo 1: Inicie o servidor

Em um terminal, execute:

```bash
cd /home/relva/SO/proj
./bin/PacmanistServer data 5 /tmp/pacmanist_register
```

O servidor ficará rodando e esperando conexões.

### Passo 2: Abra um NOVO terminal e conecte um cliente

```bash
cd /home/relva/SO/proj
./bin/PacmanistClient jogador1 /tmp/pacmanist_register data/1.p
```

### Controles do Jogo:
- **W** - Mover para cima
- **A** - Mover para esquerda  
- **S** - Mover para baixo
- **D** - Mover para direita
- **Q** - Sair do jogo

### Para jogar com múltiplos jogadores:

Abra mais terminais e execute:

```bash
# Terminal 2:
./bin/PacmanistClient jogador2 /tmp/pacmanist_register data/1.p

# Terminal 3:
./bin/PacmanistClient jogador3 /tmp/pacmanist_register data/1.p
```

Cada jogador terá sua própria sessão independente!

---

## Método 2: Script Automático

Execute o script de teste que inicia o servidor automaticamente:

```bash
cd /home/relva/SO/proj
./test_multi.sh
```

Depois em outro terminal, conecte clientes como mostrado acima.

---

## Para Parar Tudo:

```bash
pkill -9 PacmanistServer
pkill -9 PacmanistClient
```

---

## Objetivo do Jogo:

1. Comer todos os pontos (o) do tabuleiro
2. Evitar os monstros (M)
3. Chegar ao portal (@) para vencer

**Boa sorte!** 🎮
