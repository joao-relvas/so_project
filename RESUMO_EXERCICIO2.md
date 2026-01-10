# Resumo das Alterações - Exercício 2

## Ficheiros Modificados

### src/server.c

#### 1. Adicionadas Constantes e Variáveis Globais
- `#define TOP_CLIENTS_FILE "top5_clients.txt"` - Nome do ficheiro de saída
- `static volatile sig_atomic_t sigusr1_received = 0;` - Flag para indicar recepção do sinal

#### 2. Novas Funções

**sigusr1_handler(int signum)**
- Handler para o sinal SIGUSR1
- Apenas seta a flag `sigusr1_received = 1`
- Implementação minimalista seguindo boas práticas (não faz chamadas de sistema)

**generate_top5_file()**
- Coleta pontuações de todas as sessões ativas
- Ordena clientes por pontuação (ordem descendente)
- Gera ficheiro `top5_clients.txt` com os 5 melhores clientes
- Usa mutexes para garantir thread-safety

#### 3. Modificações nas Threads

**accept_connections()** - Thread Principal
- Instala o handler de SIGUSR1 usando `sigaction()`
- Verifica periodicamente a flag `sigusr1_received`
- Quando flag está setada, chama `generate_top5_file()` e reseta a flag
- Alterado para abrir pipe em modo non-blocking para permitir verificações

**session_thread()**
- Adicionado bloqueio de SIGUSR1 usando `pthread_sigmask(SIG_BLOCK, ...)`

**pacman_thread()**
- Adicionado bloqueio de SIGUSR1 usando `pthread_sigmask(SIG_BLOCK, ...)`

**ghost_thread()**
- Adicionado bloqueio de SIGUSR1 usando `pthread_sigmask(SIG_BLOCK, ...)`

**board_update_thread()**
- Adicionado bloqueio de SIGUSR1 usando `pthread_sigmask(SIG_BLOCK, ...)`

## Ficheiros Criados

### EXERCICIO2_IMPLEMENTACAO.md
Documentação completa da implementação com:
- Descrição dos requisitos
- Explicação de cada alteração
- Instruções de teste
- Observações sobre thread safety

### test_sigusr1.sh
Script de teste automatizado que:
- Inicia o servidor
- Conecta múltiplos clientes
- Envia SIGUSR1 ao servidor
- Verifica criação do ficheiro

### COMO_TESTAR_EXERCICIO2.txt
Guia rápido de teste manual

## Comportamento

### Quando SIGUSR1 é Recebido:
1. O handler `sigusr1_handler()` é executado na thread `accept_connections`
2. A flag global `sigusr1_received` é setada para 1
3. Na próxima iteração do loop, a flag é detectada
4. A função `generate_top5_file()` é chamada
5. O ficheiro é gerado com formato:
   ```
   Top 5 Clients by Score
   ======================
   
   1. Client ID: X - Points: YYY
   2. Client ID: X - Points: YYY
   ...
   ```
6. A flag é resetada para 0

### Thread Safety
- Apenas a thread principal recebe o sinal (outras bloqueiam com pthread_sigmask)
- Acesso às sessões protegido por `server.sessions_mutex`
- Acesso às pontuações protegido por `board.game_state_mutex`
- Flag usando tipo `sig_atomic_t` para acesso atômico

## Como Compilar

```bash
make clean && make
```

## Como Testar

### Teste Manual:
```bash
# Terminal 1
./bin/PacmanistServer data 5 /tmp/pacmanist_register

# Terminal 2, 3, etc
./bin/PacmanistClient /tmp/pacmanist_register

# Terminal X (anotar o PID do servidor mostrado no Terminal 1)
kill -SIGUSR1 <PID_DO_SERVIDOR>

# Verificar resultado
cat top5_clients.txt
```

### Teste Automatizado:
```bash
./test_sigusr1.sh
```

## Conformidade com os Requisitos

✅ **Rotina de tratamento de SIGUSR1 redefinida**: Implementado `sigusr1_handler()`

✅ **Servidor memoriza recepção de SIGUSR1**: Flag global `sigusr1_received`

✅ **Apenas tarefa anfitriã escuta SIGUSR1**: Handler instalado em `accept_connections()`, outras threads bloqueiam o sinal

✅ **Threads de cliente bloqueiam SIGUSR1**: Todas as threads de sessão usam `pthread_sigmask(SIG_BLOCK, ...)`

✅ **Gera ficheiro com top 5 clientes**: Função `generate_top5_file()` cria `top5_clients.txt`

✅ **Identificados pelo próprio ID**: Ficheiro mostra `session_id` de cada cliente

✅ **Ordenados por pontuação**: Ordenação descendente implementada
