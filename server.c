/*
 * server.c - Servidor de Votação Distribuída
 * 
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <time.h>

#define PORT 8080
#define MAX_CLIENTS 50 // Suporta mais que o mínimo de 20
#define MAX_OPTIONS 10
#define BUFFER_SIZE 1024

// --- Estruturas de Dados Globais ---

// Opções de votação (configurável, mínimo 3)
const char* VOTE_OPTIONS[MAX_OPTIONS] = {"Luffy", "Zoro", "Nami", "Usopp"};
const int NUM_OPTIONS = 4; // k

// Armazenamento dos votos
int vote_counts[MAX_OPTIONS] = {0};

// Armazenamento de quem já votou
char* voted_ids[MAX_CLIENTS];
int num_voters = 0;

// Estado da eleição
int election_open = 1;

// Mutex para proteger o acesso às seções críticas
pthread_mutex_t lock;
pthread_mutex_t log_lock; // Mutex separado para o arquivo de log

// --- Funções Auxiliares ---

// Registra um evento no log (eleicao.log)
void log_event(const char* message) {
    pthread_mutex_lock(&log_lock);
    
    FILE* log_file = fopen("eleicao.log", "a");
    if (log_file == NULL) {
        perror("fopen log");
        pthread_mutex_unlock(&log_lock);
        return;
    }

    // Adiciona timestamp
    time_t now = time(NULL);
    char time_str[30];
    strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M:%S", localtime(&now));
    
    fprintf(log_file, "[%s] %s\n", time_str, message);
    fclose(log_file);
    
    pthread_mutex_unlock(&log_lock);
}

// Gera o arquivo resultado_final.txt
// Esta função DEVE ser chamada DEPOIS de fechar a eleição
void generate_final_results() {
    FILE* result_file = fopen("resultado_final.txt", "w");
    if (result_file == NULL) {
        perror("fopen resultado_final");
        return;
    }

    fprintf(result_file, "--- Resultado Final da Eleição ---\n");
    for (int i = 0; i < NUM_OPTIONS; i++) {
        fprintf(result_file, "%s: %d\n", VOTE_OPTIONS[i], vote_counts[i]);
    }
    fprintf(result_file, "----------------------------------\n");
    fprintf(result_file, "Total de votos: %d\n", num_voters);
    fclose(result_file);
    
    log_event("Arquivo resultado_final.txt gerado.");
}

// Verifica se um VOTER_ID já votou
// Esta função DEVE ser chamada dentro de uma seção crítica (com mutex)
int has_voted(const char* voter_id) {
    for (int i = 0; i < num_voters; i++) {
        if (strcmp(voted_ids[i], voter_id) == 0) {
            return 1; // Já votou
        }
    }
    return 0; // Não votou
}

// Processa a conexão de um cliente (executado em uma thread)
void* handle_client(void* arg) {
    int client_sock = *(int*)arg;
    free(arg); // Libera a memória do argumento

    // Usa fdopen para tratar o socket como um arquivo (facilita ler/escrever linhas)
    FILE* client_file = fdopen(client_sock, "r+");
    if (client_file == NULL) {
        perror("fdopen");
        close(client_sock);
        return NULL;
    }
    // Desabilita o buffer para que as mensagens sejam enviadas imediatamente
    setbuf(client_file, NULL);

    char buffer[BUFFER_SIZE];
    char voter_id[100] = {0};
    char log_msg[BUFFER_SIZE];

    // 1. Esperar pelo HELLO <VOTER_ID>
    if (fgets(buffer, sizeof(buffer), client_file) == NULL) {
        fclose(client_file); // Fecha o FILE* e o socket
        return NULL;
    }
    
    buffer[strcspn(buffer, "\r\n")] = 0; // Limpa newline
    
    if (strncmp(buffer, "HELLO ", 6) == 0) {
        strncpy(voter_id, buffer + 6, sizeof(voter_id) - 1);
        fprintf(client_file, "WELCOME %s\n", voter_id);
        sprintf(log_msg, "Cliente conectado: %s", voter_id);
        log_event(log_msg);
    } else {
        fprintf(client_file, "ERR PROTOCOL (expected HELLO)\n");
        fclose(client_file);
        return NULL;
    }

    // 2. Loop de comandos
    while (fgets(buffer, sizeof(buffer), client_file) != NULL) {
        buffer[strcspn(buffer, "\r\n")] = 0; // Limpa newline

        // Trava o mutex para VERIFICAR o estado da eleição
        pthread_mutex_lock(&lock);
        int current_election_open = election_open;
        pthread_mutex_unlock(&lock);

        // --- Processamento de Comandos ---

        if (strcmp(buffer, "LIST") == 0) {
            sprintf(log_msg, "Cliente %s solicitou LIST", voter_id);
            log_event(log_msg);

            // Monta a string de opções
            char options_str[BUFFER_SIZE] = {0};
            sprintf(options_str, "OPTIONS %d", NUM_OPTIONS);
            for (int i = 0; i < NUM_OPTIONS; i++) {
                strcat(options_str, " ");
                strcat(options_str, VOTE_OPTIONS[i]);
            }
            fprintf(client_file, "%s\n", options_str);
        
        } else if (strncmp(buffer, "VOTE ", 5) == 0) {
            char* vote_option = buffer + 5;
            
            // Se a eleição estiver fechada, rejeita o voto
            if (!current_election_open) {
                fprintf(client_file, "ERR CLOSED\n");
                sprintf(log_msg, "Cliente %s tentou votar (VOTE %s) mas eleição está fechada", voter_id, vote_option);
                log_event(log_msg);
                continue;
            }

            // --- INÍCIO DA SEÇÃO CRÍTICA (VOTAÇÃO) ---
            pthread_mutex_lock(&lock);

            // Re-verifica o estado da eleição (pode ter mudado enquanto esperava o mutex)
            if (!election_open) {
                pthread_mutex_unlock(&lock);
                fprintf(client_file, "ERR CLOSED\n");
                sprintf(log_msg, "Cliente %s tentou votar (VOTE %s) mas eleição fechou (check 2)", voter_id, vote_option);
                log_event(log_msg);
                continue;
            }

            // 1. Verificar se já votou
            if (has_voted(voter_id)) {
                fprintf(client_file, "ERR DUPLICATE\n");
                sprintf(log_msg, "Cliente %s tentou votar duplicado (VOTE %s)", voter_id, vote_option);
                log_event(log_msg);
            } else {
                // 2. Verificar se a opção é válida
                int option_index = -1;
                for (int i = 0; i < NUM_OPTIONS; i++) {
                    if (strcmp(vote_option, VOTE_OPTIONS[i]) == 0) {
                        option_index = i;
                        break;
                    }
                }

                if (option_index == -1) {
                    fprintf(client_file, "ERR INVALID_OPTION\n");
                    sprintf(log_msg, "Cliente %s tentou votar em opção inválida (VOTE %s)", voter_id, vote_option);
                    log_event(log_msg);
                } else {
                    // 3. Registrar o voto (AÇÕES ATÔMICAS)
                    vote_counts[option_index]++;
                    voted_ids[num_voters] = strdup(voter_id); // Aloca memória para o ID
                    num_voters++;
                    
                    fprintf(client_file, "OK VOTED %s\n", vote_option);
                    sprintf(log_msg, "Cliente %s votou com sucesso (VOTE %s)", voter_id, vote_option);
                    log_event(log_msg);
                }
            }
            pthread_mutex_unlock(&lock);
            // --- FIM DA SEÇÃO CRÍTICA (VOTAÇÃO) ---

        } else if (strcmp(buffer, "SCORE") == 0) {
            sprintf(log_msg, "Cliente %s solicitou SCORE", voter_id);
            log_event(log_msg);

            char score_str[BUFFER_SIZE] = {0};

            // --- INÍCIO DA SEÇÃO CRÍTICA (LEITURA) ---
            pthread_mutex_lock(&lock);
            
            // Monta a string de placar
            if (election_open) {
                sprintf(score_str, "SCORE %d", NUM_OPTIONS);
            } else {
                sprintf(score_str, "CLOSED FINAL %d", NUM_OPTIONS);
            }

            for (int i = 0; i < NUM_OPTIONS; i++) {
                char temp[50];
                sprintf(temp, " %s:%d", VOTE_OPTIONS[i], vote_counts[i]);
                strcat(score_str, temp);
            }
            pthread_mutex_unlock(&lock);
            // --- FIM DA SEÇÃO CRÍTICA (LEITURA) ---

            fprintf(client_file, "%s\n", score_str);

        } else if (strcmp(buffer, "BYE") == 0) {
            fprintf(client_file, "BYE\n");
            sprintf(log_msg, "Cliente %s desconectou (BYE)", voter_id);
            log_event(log_msg);
            break; // Sai do loop
        
        } else {
            fprintf(client_file, "ERR UNKNOWN_COMMAND\n");
            sprintf(log_msg, "Cliente %s enviou comando desconhecido: %s", voter_id, buffer);
            log_event(log_msg);
        }
    }

    // Tolerância a falhas: se o cliente cair (fgets retornar NULL), 
    // o voto é mantido se já foi registrado.
    if (strlen(voter_id) > 0) {
         sprintf(log_msg, "Cliente %s desconectado (conexão perdida)", voter_id);
         log_event(log_msg);
    }
    
    fclose(client_file); // Fecha o FILE* e o socket
    return NULL;
}

// Thread para o comando administrativo (via stdin do servidor)
void* admin_thread(void* arg) {
    int server_fd = *(int*)arg;
    char buffer[100];

    printf("Console de Admin: Digite 'ADMIN CLOSE' para encerrar a eleição.\n");

    while (fgets(buffer, sizeof(buffer), stdin)) {
        buffer[strcspn(buffer, "\r\n")] = 0; // Limpa newline

        if (strcmp(buffer, "ADMIN CLOSE") == 0) {
            printf("ADMIN: Recebido comando para fechar a eleição.\n");
            log_event("ADMIN: Comando ADMIN CLOSE recebido.");

            // --- INÍCIO DA SEÇÃO CRÍTICA (ADMIN) ---
            pthread_mutex_lock(&lock);
            
            if (election_open) {
                election_open = 0;
                printf("ADMIN: Eleição está oficialmente FECHADA.\n");
                printf("ADMIN: Gerando resultados finais...\n");
                generate_final_results();
            } else {
                printf("ADMIN: Eleição já estava fechada.\n");
            }
            
            pthread_mutex_unlock(&lock);
            // --- FIM DA SEÇÃO CRÍTICA (ADMIN) ---

            // Fecha o socket principal do servidor para parar o loop accept()
            close(server_fd);
            break;
        }
    }
    printf("ADMIN: Thread de admin encerrada.\n");
    return NULL;
}

// --- Função Principal (main) ---
int main() {
    int server_fd, client_sock;
    struct sockaddr_in server_addr, client_addr;
    socklen_t client_len = sizeof(client_addr);

    // Inicializa os mutex
    if (pthread_mutex_init(&lock, NULL) != 0) {
        perror("Mutex init failed");
        return 1;
    }
    if (pthread_mutex_init(&log_lock, NULL) != 0) {
        perror("Log mutex init failed");
        return 1;
    }

    // 1. Criar o socket
    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd == -1) {
        perror("socket");
        return 1;
    }
    
    // Permite reuso do endereço
    int opt = 1;
    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        perror("setsockopt");
    }


    // 2. Bind (associar) o socket a um IP/Porta
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY; // Aceita conexões de qualquer IP
    server_addr.sin_port = htons(PORT);

    if (bind(server_fd, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        perror("bind");
        return 1;
    }

    // 3. Listen (escutar) por conexões
    if (listen(server_fd, MAX_CLIENTS) < 0) { // Backlog de MAX_CLIENTS
        perror("listen");
        return 1;
    }

    printf("Servidor de votação iniciado na porta %d.\n", PORT);
    log_event("Servidor iniciado.");

    // 4. Criar a thread de admin
    pthread_t admin_tid;
    pthread_create(&admin_tid, NULL, admin_thread, (void*)&server_fd);

    // 5. Loop principal (aceitar conexões)
    while (1) {
        client_sock = accept(server_fd, (struct sockaddr*)&client_addr, &client_len);
        
        if (client_sock < 0) {
            // Isso vai acontecer quando o admin fechar o server_fd
            perror("accept");
            break; // Sai do loop
        }

        char client_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, INET_ADDRSTRLEN);
        printf("Conexão aceita de %s:%d\n", client_ip, ntohs(client_addr.sin_port));

        // Aloca memória para passar o socket para a thread
        int* p_client_sock = malloc(sizeof(int));
        *p_client_sock = client_sock;

        // Cria uma nova thread para o cliente
        pthread_t tid;
        if (pthread_create(&tid, NULL, handle_client, (void*)p_client_sock) != 0) {
            perror("pthread_create");
            free(p_client_sock);
            close(client_sock);
        }
        
        // Desanexa a thread (não precisamos dar join)
        pthread_detach(tid);
    }

    // 6. Encerramento
    printf("Servidor encerrando...\n");
    log_event("Servidor encerrando.");

    // Espera a thread de admin terminar
    pthread_join(admin_tid, NULL);
    
    // Libera os mutex
    pthread_mutex_destroy(&lock);
    pthread_mutex_destroy(&log_lock);

    // TODO: Idealmente, deveríamos liberar a memória de 'voted_ids' (strdup)
    // Mas para este projeto, o SO vai liberar tudo ao encerrar.
    
    return 0;
}