# PacmanIST - Servidor Multi-Sessão

## Descrição

Este projeto implementa um servidor de jogo Pacman que suporta múltiplas sessões concorrentes através de **named pipes** (FIFOs), conforme especificado no enunciado.

## Arquitetura

### Servidor (PacmanistServer)

O servidor implementa a arquitetura descrita no enunciado:

#### Componentes Principais:

1. **Tarefa Anfitriã (Registration Thread)**
   - Escuta no FIFO de registo (`/tmp/pacmanist_register`)
   - Recebe pedidos de conexão de clientes
   - Gerencia pool de sessões (máximo configurável via `max_games`)
   - Cria e inicializa novas sessões para cada cliente

2. **Tarefa Gestora de Sessão (Session Manager Thread)**
   - Uma thread por sessão ativa
   - Carrega o tabuleiro do jogo
   - Coordena as tarefas do Pacman e Monstros
   - Gerencia o ciclo de vida da sessão

3. **Tarefa do Pacman (Pacman Thread)**
   - Lê comandos do cliente via FIFO de pedido
   - Processa movimentos: W (cima), S (baixo), A (esquerda), D (direita)
   - Atualiza estado do jogo (vitória, game over)
   - Uma thread por sessão

4. **Tarefas dos Monstros (Monster Threads)**
   - Uma thread por monstro no tabuleiro
   - Executa movimentos automáticos dos monstros
   - Detecta colisões com Pacman
   - Threads independentes que executam concorrentemente

5. **Tarefa de Atualização do Tabuleiro (Board Update Thread)**
   - Envia atualizações periódicas do tabuleiro para o cliente
   - Via FIFO de notificação
   - Frequência baseada no campo `tempo` do tabuleiro

### Cliente (PacmanistClient)

Implementa a API cliente conforme especificação:

#### Funções Principais:

- `pacman_connect()` - Estabelece conexão com servidor
- `pacman_disconnect()` - Termina sessão
- `pacman_play()` - Envia comando de jogo
- `receive_board_update()` - Recebe atualizações do tabuleiro

#### Componentes:

1. **Main Thread** - Processa input do utilizador
2. **Receiver Thread** - Recebe e processa atualizações do servidor

## Protocolo de Comunicação

### Mensagens

Todas as mensagens iniciam com um `OP_CODE` (1 byte):

#### OP_CODE = 1 (CONNECT)
- **Cliente → Servidor** (via FIFO de registo)
  ```
  [OP_CODE=1][req_pipe_path\0][notif_pipe_path\0]
  ```
- **Servidor → Cliente** (via FIFO de notificação)
  ```
  [OP_CODE=1][result]
  ```
  - `result = 0`: Sucesso
  - `result = 1`: Erro

#### OP_CODE = 2 (DISCONNECT)
- **Cliente → Servidor** (via FIFO de pedido)
  ```
  [OP_CODE=2]
  ```

#### OP_CODE = 3 (PLAY)
- **Cliente → Servidor** (via FIFO de pedido)
  ```
  [OP_CODE=3][command]
  ```
  - `command`: W, A, S, D, Q

#### OP_CODE = 4 (BOARD)
- **Servidor → Cliente** (via FIFO de notificação)
  ```
  [OP_CODE=4][width][height][tempo][victory][game_over][accumulated_points][board_data]
  ```
  - Todos os campos inteiros (4 bytes cada)
  - `board_data`: array de caracteres (width × height bytes)

## Named Pipes Utilizados

### FIFO de Registo (Global)
- **Nome**: `/tmp/pacmanist_register` (configurável)
- **Uso**: Clientes enviam pedidos de conexão
- **Direção**: Cliente (write) → Servidor (read)

### FIFOs por Cliente (Criados pelo cliente)
- **FIFO de Pedido**: `/tmp/<client_id>_request`
  - Cliente (write) → Servidor (read)
  - Comandos de jogo (PLAY, DISCONNECT)

- **FIFO de Notificação**: `/tmp/<client_id>_notification`
  - Servidor (write) → Cliente (read)
  - Atualizações do tabuleiro, confirmação de conexão

## Compilação

```bash
# Compilar servidor
make server

# Compilar cliente
make client

# Compilar tudo (servidor + cliente + jogo standalone)
make all

# Limpar
make clean
```

## Execução

### Iniciar Servidor

```bash
# Sintaxe
./bin/PacmanistServer <levels_dir> <max_games> [register_pipe]

# Exemplo: servidor com máximo de 2 jogos concorrentes
./bin/PacmanistServer data 2

# Exemplo: servidor com pipe de registo customizado
./bin/PacmanistServer data 5 /tmp/my_pacman_server
```

**Parâmetros:**
- `levels_dir`: Diretório contendo ficheiros de níveis (.lvl, .p, .m)
- `max_games`: Número máximo de sessões concorrentes (1-10)
- `register_pipe`: (Opcional) Caminho customizado para FIFO de registo

### Iniciar Cliente

```bash
# Sintaxe
./bin/PacmanistClient <client_id> <register_pipe> [commands_file]

# Exemplo: cliente interativo
./bin/PacmanistClient player1 /tmp/pacmanist_register

# Exemplo: cliente com comandos de ficheiro
./bin/PacmanistClient bot1 /tmp/pacmanist_register commands.txt
```

**Parâmetros:**
- `client_id`: Identificador único do cliente
- `register_pipe`: Caminho para FIFO de registo do servidor
- `commands_file`: (Opcional) Ficheiro com comandos automáticos

### Teste Multi-Sessão

Use o script de teste fornecido:

```bash
./test_server.sh
```

Depois abra novos terminais e execute:

```bash
# Terminal 2
./bin/PacmanistClient client1 /tmp/pacmanist_register

# Terminal 3
./bin/PacmanistClient client2 /tmp/pacmanist_register
```

## Controles

- **W** - Mover para cima
- **A** - Mover para esquerda
- **S** - Mover para baixo
- **D** - Mover para direita
- **Q** - Sair do jogo

## Estruturas de Dados Principais

### Session (session_t)
```c
typedef struct {
    int session_id;
    bool active;
    char req_pipe_path[MAX_PIPE_PATH_LENGTH + 1];
    char notif_pipe_path[MAX_PIPE_PATH_LENGTH + 1];
    int req_fd;
    int notif_fd;
    board_t* game_board;
    pthread_t pacman_thread;
    pthread_t monster_threads[MAX_GHOSTS];
    pthread_t board_update_thread;
    pthread_mutex_t session_mutex;
    bool session_running;
} session_t;
```

### Board (board_t)
Estendido com campos para suporte multi-threading:
```c
typedef struct {
    // ... campos existentes ...
    int game_running;
    int game_over;
    int next_level;
    int victory;
    int accumulated_points;
    pthread_mutex_t game_state_mutex;
    pthread_mutex_t pacman_mutex;
    pthread_mutex_t ghost_mutex[MAX_GHOSTS];
} board_t;
```

## Sincronização

### Mutexes Utilizados:

1. **sessions_mutex** - Protege array global de sessões
2. **session_mutex** - Protege estado individual de cada sessão
3. **game_state_mutex** - Protege flags de estado do jogo
4. **pacman_mutex** - Protege dados do Pacman
5. **ghost_mutex[i]** - Protege dados de cada monstro
6. **pos_mutex** - Protege cada posição do tabuleiro

### Semáforos:
- Utiliza-se `select()` com timeout para polling não-bloqueante dos FIFOs

## Gestão de Recursos

### Criação de Sessão:
1. Cliente cria FIFOs de pedido e notificação
2. Cliente envia pedido de conexão ao FIFO de registo
3. Servidor aceita conexão, abre FIFOs do cliente
4. Servidor envia confirmação
5. Servidor cria threads de gestão de jogo

### Término de Sessão:
1. Cliente envia DISCONNECT ou fecha FIFOs
2. Servidor detecta desconexão
3. Threads de jogo terminam
4. Servidor fecha FIFOs
5. Servidor marca sessão como inativa
6. Cliente apaga FIFOs do sistema

## Tratamento de Erros

- **Sessões cheias**: Servidor rejeita conexão (no futuro pode enviar mensagem de erro)
- **Desconexão abrupta**: Servidor detecta via read() retornando <= 0
- **Sinais**: SIGPIPE é ignorado, SIGINT/SIGTERM terminam servidor graciosamente
- **Thread safety**: Todos os acessos a dados partilhados protegidos por mutexes

## Limitações e Trabalho Futuro

### Implementado:
✅ Servidor multi-sessão com named pipes  
✅ Pool de sessões configurável (max_games)  
✅ Tarefas independentes para Pacman e Monstros  
✅ Comunicação bidirecional via FIFOs  
✅ Protocolo de mensagens completo  
✅ Sincronização thread-safe  
✅ Gestão automática de recursos  

### Melhorias Possíveis:
- Sistema de log para debug de múltiplas sessões
- Suporte a múltiplos níveis por sessão
- Estatísticas de sessões ativas
- Reconexão automática de clientes
- Limite de tempo por sessão
- Fila de espera quando sessões estão cheias

## Ficheiros Principais

```
src/
├── server.c              # Implementação do servidor multi-sessão
├── board.c               # Lógica do tabuleiro e movimentos
├── parser.c              # Parsing de ficheiros de nível
└── client/
    ├── api.c             # API cliente (connect, disconnect, play)
    ├── client_main.c     # Main do cliente com UI
    └── display.c         # Renderização do tabuleiro (ncurses)

include/
├── server.h              # Declarações do servidor
├── protocol.h            # Definições do protocolo
├── api.h                 # Interface da API cliente
└── board.h               # Estruturas de dados do jogo
```

## Autoria

Projeto desenvolvido para a disciplina de Sistemas Operativos.  
Implementação completa do servidor multi-sessão com named pipes conforme especificação.

## Licença

Código académico - uso educacional.
