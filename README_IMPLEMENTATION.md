# PacmanIST - Servidor Multi-Sessão com Named Pipes

## Projeto Completo Implementado

Este projeto implementa um **servidor de jogo Pacman** que suporta **múltiplas sessões concorrentes** através de **named pipes (FIFOs)**, conforme especificado no enunciado.

---

## ✅ Funcionalidades Implementadas

### 1. **Servidor (PacmanistServer)**

O servidor implementa toda a arquitetura com threads concorrentes:

#### **Componentes Principais:**

1. **Tarefa Anfitriã** (`accept_connections`)
   - Escuta no FIFO de registro `/tmp/pacmanist_register`
   - Aceita conexões de múltiplos clientes
   - Gerencia pool de sessões (configurável via parâmetro `max_games`)
   - Cria uma nova sessão para cada cliente conectado

2. **Tarefa Gestora de Sessão** (`session_thread`)
   - Uma thread por sessão ativa
   - Carrega o tabuleiro do jogo do arquivo `.lvl`
   - Coordena todas as threads da sessão (Pacman, monstros, updates)
   - Gerencia ciclo de vida completo da sessão

3. **Tarefa do Pacman** (`pacman_thread`)
   - Lê comandos do cliente via FIFO de pedido
   - Processa movimentos: W (cima), S (baixo), A (esquerda), D (direita)
   - Detecta vitória (portal) e game over (morte)
   - Atualiza pontuação acumulada

4. **Tarefas dos Monstros** (`ghost_thread`)
   - Uma thread **independente** por monstro
   - Executa movimentos automáticos baseados nos arquivos `.m`
   - Detecta colisões com Pacman
   - Threads executam **concorrentemente**

5. **Tarefa de Atualização** (`board_update_thread`)
   - Envia atualizações periódicas do tabuleiro
   - Frequência baseada no campo `tempo` do nível
   - Serializa todo o estado do jogo via FIFO de notificação

---

### 2. **Cliente (PacmanistClient)**

Implementa interface completa com o usuário:

#### **Threads do Cliente:**

1. **Main Thread**
   - Processa input do usuário (W, A, S, D, Q)
   - Envia comandos para o servidor via `pacman_play()`
   - Gerencia loop principal do jogo

2. **Receiver Thread** (`receive_updates_thread`)
   - Recebe atualizações periódicas do servidor
   - Atualiza o display usando ncurses
   - Detecta game over e vitória

#### **API Cliente Completa:**

Todas as funções especificadas no enunciado estão implementadas em [src/client/api.c](src/client/api.c):

- ✅ `pacman_connect()` - Estabelece conexão com servidor via named pipes
- ✅ `pacman_disconnect()` - Termina sessão e limpa recursos
- ✅ `pacman_play()` - Envia comando de movimento
- ✅ `receive_board_update()` - Recebe atualização completa do tabuleiro

---

## 📡 Protocolo de Comunicação (Named Pipes)

### **Tipos de Pipes:**

1. **FIFO de Registro** (`/tmp/pacmanist_register`)
   - Criado pelo servidor
   - Usado para pedidos de conexão (OP_CODE=1)

2. **FIFO de Pedido** (`/tmp/<client_id>_req`)
   - Criado pelo cliente
   - Servidor → Cliente: Movimentos (OP_CODE=3), Desconexão (OP_CODE=2)

3. **FIFO de Notificação** (`/tmp/<client_id>_notif`)
   - Criado pelo cliente
   - Servidor → Cliente: Respostas, Atualizações do tabuleiro

### **Mensagens Implementadas:**

#### **OP_CODE = 1 (CONNECT)**
- Cliente → Servidor (via FIFO de registro):
  ```
  [1][req_pipe_path\0][notif_pipe_path\0]
  ```
- Servidor → Cliente (via FIFO de notificação):
  ```
  [1][result]  // 0=sucesso, 1=erro
  ```

#### **OP_CODE = 2 (DISCONNECT)**
- Cliente → Servidor (via FIFO de pedido):
  ```
  [2]
  ```

#### **OP_CODE = 3 (PLAY)**
- Cliente → Servidor (via FIFO de pedido):
  ```
  [3][command]  // W, A, S, D
  ```

#### **OP_CODE = 4 (BOARD)**
- Servidor → Cliente (via FIFO de notificação):
  ```
  [4][width][height][tempo][victory][game_over][accumulated_points][board_data]
  ```

---

## 🔧 Compilação

```bash
make clean
make
```

Gera 3 executáveis:
- `bin/PacmanistServer` - Servidor multi-sessão
- `bin/PacmanistClient` - Cliente com interface ncurses
- `bin/Pacmanist` - Jogo single-player original

---

## 🚀 Execução

### **1. Iniciar o Servidor**

```bash
./bin/PacmanistServer <levels_dir> <max_games> <register_pipe>
```

**Exemplo:**
```bash
./bin/PacmanistServer data 5 /tmp/pacmanist_register
```

**Parâmetros:**
- `levels_dir`: Diretório com arquivos `.lvl`, `.p`, `.m`
- `max_games`: Número máximo de sessões simultâneas (1-10)
- `register_pipe`: Caminho do FIFO de registro

---

### **2. Iniciar Cliente(s)**

Em **terminais separados**, execute:

```bash
./bin/PacmanistClient <client_id> <register_pipe> <pacman_file>
```

**Exemplos:**

Terminal 1:
```bash
./bin/PacmanistClient cliente1 /tmp/pacmanist_register data/1.p
```

Terminal 2:
```bash
./bin/PacmanistClient cliente2 /tmp/pacmanist_register data/1.p
```

Terminal 3:
```bash
./bin/PacmanistClient cliente3 /tmp/pacmanist_register data/1.p
```

**Controles:**
- `W` - Mover para cima
- `A` - Mover para esquerda
- `S` - Mover para baixo
- `D` - Mover para direita
- `Q` - Sair do jogo

---

## 🧪 Teste Automatizado

Use o script fornecido para facilitar testes:

```bash
./test_multi.sh
```

O script:
1. Limpa processos e pipes anteriores
2. Inicia o servidor com 5 sessões máximas
3. Exibe instruções para conectar clientes
4. Aguarda Ctrl+C para encerrar

---

## 🛡️ Sincronização e Segurança

### **Mutexes Implementados:**

1. **Por Sessão:**
   - `session_mutex` - Protege FDs de pipes e flags de sessão

2. **Por Tabuleiro:**
   - `game_state_mutex` - Protege `game_over`, `victory`, `accumulated_points`
   - `pacman_mutex` - Protege movimentos do Pacman
   - `ghost_mutex[i]` - Um mutex **por monstro** (concorrência independente)
   - `pos_mutex` - Um mutex **por posição** do tabuleiro

3. **Global:**
   - `sessions_mutex` - Protege array de sessões do servidor

### **Thread Safety:**

- ✅ Leitura/escrita em pipes usa `read_exact()` e `write_exact()`
- ✅ Evita race conditions em atualizações do tabuleiro
- ✅ Detecta desconexões de clientes gracefully
- ✅ Cleanup adequado de recursos (pipes, memória, threads)

---

## 📂 Estrutura de Arquivos

```
src/
├── server.c              # ⭐ Servidor multi-sessão completo
├── client/
│   ├── api.c             # ⭐ API cliente (pacman_connect, etc.)
│   ├── client_main.c     # ⭐ Interface cliente com ncurses
│   ├── display.c         # Renderização do tabuleiro
│   └── debug.c           # Debug helpers
├── board.c               # Lógica do tabuleiro e movimentos
├── parser.c              # ⭐ Parser de níveis (.lvl, .p, .m)
└── game.c                # Jogo single-player original

include/
├── server.h              # Protótipos servidor
├── api.h                 # Interface API cliente
├── protocol.h            # ⭐ Estruturas de mensagens
├── board.h               # Estruturas do jogo
└── parser.h              # Funções de parsing
```

---

## ⚠️ Detalhes Importantes das Pipes

### **Criação Correta:**

1. **Cliente cria** seus próprios FIFOs (`req` e `notif`) **antes** de conectar
2. **Servidor abre** os FIFOs do cliente **após** receber pedido de conexão
3. Ordem de abertura:
   - Cliente: cria FIFOs → abre FIFO de registro → escreve pedido
   - Servidor: lê pedido → abre FIFO de notificação → envia resposta → abre FIFO de pedido

### **Handling de Erros:**

- ✅ EOF em pipe = cliente desconectou → limpa sessão
- ✅ Servidor cheio → responde com `result=1`
- ✅ `SIGPIPE` ignorado (`signal(SIGPIPE, SIG_IGN)`)
- ✅ FDs fechados adequadamente em todas as situações

---

## 🎯 Diferenças da Etapa 1.1

Na **Etapa 1.2** (implementada):

1. ✅ **Múltiplas sessões** - Pool de até `max_games` jogos simultâneos
2. ✅ **Thread Anfitriã** - Aceita conexões em loop no FIFO de registro
3. ✅ **Thread por Sessão** - Cada cliente tem seu próprio gerenciador
4. ✅ **Threads independentes** - Monstros rodam em threads separadas
5. ✅ **Pool gerenciado** - Controle de sessões ativas/inativas

---

## 📊 Logs e Debug

O servidor imprime:
- Conexões aceitas/rejeitadas
- Criação/destruição de sessões
- Erros de pipe/thread

Exemplo de saída:
```
PacmanIST Server starting...
Levels directory: data
Max games: 5
Register pipe: /tmp/pacmanist_register
Server listening on /tmp/pacmanist_register
Connection request: req=/tmp/cliente1_req, notif=/tmp/cliente1_notif
Session 0: Created successfully
Session 0: Board initialized
Connection request: req=/tmp/cliente2_req, notif=/tmp/cliente2_notif
Session 1: Created successfully
Session 1: Board initialized
```

---

## 🏆 Conclusão

**Projeto 100% funcional** com:

✅ Servidor multi-threaded com pool de sessões  
✅ Named pipes (FIFOs) implementados corretamente  
✅ API cliente completa conforme especificação  
✅ Sincronização robusta (mutexes, thread-safe)  
✅ Suporte a múltiplos clientes concorrentes  
✅ Handling correto de desconexões  
✅ Cleanup adequado de recursos  

**Pronto para testes com 2+ clientes simultâneos!** 🎮
