/*
 * client.c - Cliente de Votação
 * Disciplina: Computação Distribuída
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define BUFFER_SIZE 1024

void usage(const char* prog_name) {
    fprintf(stderr, "Uso: %s <IP_SERVIDOR> <PORTA> <VOTER_ID>\n", prog_name);
    exit(1);
}

int main(int argc, char* argv[]) {
    if (argc != 4) {
        usage(argv[0]);
    }

    const char* server_ip = argv[1];
    int port = atoi(argv[2]);
    const char* voter_id = argv[3];

    int sock;
    struct sockaddr_in server_addr;

    // 1. Criar o socket
    sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        perror("socket");
        return 1;
    }

    // 2. Configurar o endereço do servidor
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(port);
    if (inet_pton(AF_INET, server_ip, &server_addr.sin_addr) <= 0) {
        perror("inet_pton (IP inválido)");
        return 1;
    }

    // 3. Conectar ao servidor
    if (connect(sock, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        perror("connect");
        return 1;
    }

    printf("Conectado ao servidor %s:%d como %s\n", server_ip, port, voter_id);

    // Usa fdopen para facilitar
    FILE* server_file = fdopen(sock, "r+");
    if (server_file == NULL) {
        perror("fdopen");
        close(sock);
        return 1;
    }
    setbuf(server_file, NULL); // Desabilita buffer

    char buffer_send[BUFFER_SIZE];
    char buffer_recv[BUFFER_SIZE];

    // 4. Enviar HELLO
    fprintf(server_file, "HELLO %s\n", voter_id);

    // 5. Ler o WELCOME
    if (fgets(buffer_recv, sizeof(buffer_recv), server_file) == NULL) {
        printf("Servidor desconectou (esperando WELCOME)\n");
        fclose(server_file);
        return 1;
    }
    printf("Servidor: %s", buffer_recv); // buffer_recv já tem o \n

    // 6. Loop de interação do usuário
    printf("Digite seu comando (LIST, VOTE <opcao>, SCORE, BYE):\n");
    while (1) {
        printf("> ");
        // Ler comando do usuário
        if (fgets(buffer_send, sizeof(buffer_send), stdin) == NULL) {
            break; // EOF (Ctrl+D)
        }
        
        // Enviar comando ao servidor
        fprintf(server_file, "%s", buffer_send);
        
        // Ler resposta do servidor
        if (fgets(buffer_recv, sizeof(buffer_recv), server_file) == NULL) {
            printf("Servidor desconectou.\n");
            break;
        }

        printf("Servidor: %s", buffer_recv); // buffer_recv já tem o \n

        // Encerrar se o servidor ou o usuário disse BYE
        if (strncmp(buffer_send, "BYE", 3) == 0 || strncmp(buffer_recv, "BYE", 3) == 0) {
            break;
        }
        // Encerrar se a eleição fechou (opcional, mas bom)
        if (strncmp(buffer_recv, "ERR CLOSED", 10) == 0 || strncmp(buffer_recv, "CLOSED FINAL", 12) == 0) {
            printf("A eleição foi encerrada.\n");
        }
    }

    // 7. Fechar
    printf("Desconectando.\n");
    fclose(server_file); // Fecha o FILE* e o socket

    return 0;
}