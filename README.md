# Projeto Prático: Sistema de Votação Distribuído

Este projeto implementa um servidor de votação concorrente em C usando Sockets TCP e Pthreads.

## Componentes

* `server.c`: O servidor de votação. Aceita múltiplos clientes, gerencia votos e estado da eleição.
* `client.c`: O cliente de votação. Permite que um usuário se conecte e interaja com o servidor.
* `eleicao.log`: Arquivo de log gerado pelo servidor com os eventos.
* `resultado_final.txt`: Arquivo com o placar final, gerado após o fechamento da eleição.

## Compilação

O servidor requer a biblioteca `pthread`.

```bash
# Compilar o servidor
gcc server.c -o server -lpthread

# Compilar o cliente
gcc client.c -o client

Execução
1. Servidor
Inicie o servidor primeiro. Ele usará a porta 8080 por padrão.

Bash

./server
O servidor ficará rodando. Para encerrar a eleição, digite ADMIN CLOSE no terminal onde o servidor está rodando e pressione Enter.

2. Cliente
Abra múltiplos terminais para simular os vários clientes (mínimo de 20 para o teste).

Execute o cliente informando o IP do servidor (use 127.0.0.1 se for na mesma máquina), a porta (8080) e um VOTER_ID único para cada cliente.

Bash

# Terminal 1
./client 127.0.0.1 8080 eleitor_001

# Terminal 2
./client 127.0.0.1 8080 eleitor_002

# Terminal 3
./client 127.0.0.1 8080 eleitor_003
...e assim por diante.

Comandos do Cliente
Após conectar, você pode usar os seguintes comandos:

LIST: Vê as opções de voto.

VOTE <opcao>: Registra seu voto (ex: VOTE Luffy).

SCORE: Vê o placar parcial (ou final, se a eleição tiver fechado).

BYE: Desconecta do servidor.