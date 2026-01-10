# Exercício 2 - Terminação das ligações aos clientes usando sinais

## Implementação Completa

### Objetivo
Estender o PacmanIST para que o servidor possa gerar um ficheiro com os 5 clientes com maior pontuação ao receber o sinal SIGUSR1.

### Requisitos Implementados

1. ✅ **Handler de SIGUSR1**: Definida uma rotina de tratamento do sinal SIGUSR1 que memoriza quando o sinal foi recebido
2. ✅ **Thread Principal**: Apenas a tarefa anfitriã (accept_connections) escuta o SIGUSR1
3. ✅ **Bloqueio nas Threads de Cliente**: Todas as threads de sessão bloqueiam SIGUSR1 usando pthread_sigmask com SIG_BLOCK
4. ✅ **Geração do Ficheiro**: Quando SIGUSR1 é recebido, gera ficheiro com top 5 clientes por pontuação

## Alterações Realizadas

### 1. Variável Global Volátil (linha ~20)
```c
static volatile sig_atomic_t sigusr1_received = 0;
```
- Tipo `sig_atomic_t` garante acesso atômico
- `volatile` previne otimizações do compilador

### 2. Handler do Sinal (linha ~50)
```c
void sigusr1_handler(int signum) {
    (void)signum;
    sigusr1_received = 1;
}
```
- Handler simples que apenas seta a flag
- Evita chamadas de sistema dentro do handler (boa prática)

### 3. Função de Geração do Ficheiro (linha ~55)
```c
void generate_top5_file() {
    // Coleta pontuações de todas as sessões ativas
    // Ordena por pontuação (descendente)
    // Gera ficheiro top5_clients.txt com os 5 melhores
}
```

**Características:**
- Protege acesso às sessões com mutex
- Ordena clientes por pontuação usando bubble sort
- Gera ficheiro formatado com os top 5
- Limita a 5 clientes ou menos se houver menos ativos

### 4. Configuração do Handler na Thread Principal (linha ~567)
```c
void* accept_connections(void* arg) {
    // Setup SIGUSR1 handler
    struct sigaction sa;
    sa.sa_handler = sigusr1_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGUSR1, &sa, NULL);
    
    // ... resto do código
}
```

### 5. Verificação Periódica da Flag (linha ~589 e ~617)
```c
// No início do loop principal
if (sigusr1_received) {
    sigusr1_received = 0;
    printf("SIGUSR1 received! Generating top 5 clients file...\n");
    generate_top5_file();
}
```

### 6. Bloqueio de SIGUSR1 em Todas as Threads de Sessão

**Thread de Sessão (session_thread):**
```c
void* session_thread(void* arg) {
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);
    pthread_sigmask(SIG_BLOCK, &set, NULL);
    // ...
}
```

**Thread do Pacman (pacman_thread):**
```c
void* pacman_thread(void* arg) {
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);
    pthread_sigmask(SIG_BLOCK, &set, NULL);
    // ...
}
```

**Thread dos Fantasmas (ghost_thread):**
```c
void* ghost_thread(void* arg) {
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);
    pthread_sigmask(SIG_BLOCK, &set, NULL);
    // ...
}
```

**Thread de Atualização do Board (board_update_thread):**
```c
void* board_update_thread(void* arg) {
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);
    pthread_sigmask(SIG_BLOCK, &set, NULL);
    // ...
}
```

## Como Testar

### Teste Manual

1. **Iniciar o servidor:**
   ```bash
   ./bin/PacmanistServer data 5 /tmp/pacmanist_register
   ```
   O servidor imprimirá seu PID: `SIGUSR1 handler installed (PID: XXXXX)`

2. **Conectar clientes:**
   ```bash
   ./bin/PacmanistClient /tmp/pacmanist_register
   ```
   (Abrir em múltiplos terminais para ter vários clientes jogando)

3. **Enviar SIGUSR1:**
   ```bash
   kill -SIGUSR1 <PID_DO_SERVIDOR>
   ```

4. **Verificar o ficheiro gerado:**
   ```bash
   cat top5_clients.txt
   ```

### Teste Automático

Execute o script de teste fornecido:
```bash
./test_sigusr1.sh
```

## Formato do Ficheiro Gerado

```
Top 5 Clients by Score
======================

1. Client ID: 2 - Points: 150
2. Client ID: 0 - Points: 100
3. Client ID: 1 - Points: 75
4. Client ID: 3 - Points: 50
5. Client ID: 4 - Points: 25
```

## Sincronização e Thread Safety

### Proteções Implementadas
1. **Acesso às Sessões**: Protegido por `server.sessions_mutex`
2. **Pontuações do Board**: Protegido por `board.game_state_mutex`
3. **Flag Volátil**: Tipo `sig_atomic_t` garante acesso atômico

### Bloqueio de Sinais
- Apenas a thread `accept_connections` recebe SIGUSR1
- Todas as outras threads bloqueiam o sinal usando `pthread_sigmask`
- Isso garante que o handler não é executado em contextos inesperados

## Observações Importantes

1. **Não-Bloqueante**: O pipe de registo foi alterado para abrir em modo `O_NONBLOCK` inicialmente, permitindo verificações periódicas do sinal
2. **Segurança**: O handler apenas seta uma flag; todo o processamento ocorre na thread principal
3. **Flexibilidade**: Funciona com qualquer número de clientes (0 a MAX_SESSIONS)
4. **Ordenação**: Implementa ordenação simples por bubble sort (suficiente para MAX_SESSIONS=10)

## Compilação

```bash
make clean && make
```

Todos os arquivos são compilados com:
- `-D_POSIX_C_SOURCE=200809L` para suporte completo a POSIX
- `-lpthread` para threading
- Verificações de thread safety com `-fsanitize=thread`
