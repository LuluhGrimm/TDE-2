#include <iostream>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <string>
#include <vector>
#include <stdexcept>
#include <nlohmann/json.hpp>

// Usando o namespace para facilitar o uso da biblioteca JSON
using json = nlohmann::json;

// Define o caminho do socket local
const std::string SOCKET_PATH = "/tmp/server_socket.sock";

// Função para enviar o status em formato JSON para o frontend
void sendStatus(const std::string& status, const std::string& message = "") {
    json j;
    j["status"] = status;
    if (!message.empty()) {
        j["message"] = message;
    }
    std::cout << j.dump() << std::endl;
}

int main() {
    int server_fd, client_fd;
    struct sockaddr_un server_addr, client_addr;
    socklen_t client_len;

    // Remove o socket se ele já existir para evitar o erro "Address already in use"
    unlink(SOCKET_PATH.c_str());

    // 1. Criar o socket do servidor
    server_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (server_fd == -1) {
        sendStatus("error", "Erro ao criar o socket do servidor.");
        return 1;
    }

    // Configura o endereço do servidor
    memset(&server_addr, 0, sizeof(struct sockaddr_un));
    server_addr.sun_family = AF_UNIX;
    strncpy(server_addr.sun_path, SOCKET_PATH.c_str(), sizeof(server_addr.sun_path) - 1);

    // 2. Vincular (bind) o socket a um endereço
    if (bind(server_fd, (struct sockaddr*)&server_addr, sizeof(struct sockaddr_un)) == -1) {
        sendStatus("error", "Erro ao vincular o socket.");
        close(server_fd);
        return 1;
    }

    // 3. Colocar o servidor em modo de escuta (listen)
    if (listen(server_fd, 5) == -1) {
        sendStatus("error", "Erro ao colocar o servidor em modo de escuta.");
        close(server_fd);
        return 1;
    }

    sendStatus("ready", "Servidor pronto e escutando por conexões...");

    // 4. Aceitar a conexão do cliente
    client_len = sizeof(struct sockaddr_un);
    client_fd = accept(server_fd, (struct sockaddr*)&client_addr, &client_len);
    if (client_fd == -1) {
        sendStatus("error", "Erro ao aceitar a conexão do cliente.");
        close(server_fd);
        return 1;
    }

    sendStatus("connected", "Cliente conectado. Aguardando mensagens...");

    // 5. Ler e escrever mensagens
    char buffer[256];
    ssize_t bytes_read;
    while ((bytes_read = recv(client_fd, buffer, sizeof(buffer), 0)) > 0) {
        std::string message(buffer, bytes_read);
        
        // Simula o processamento da mensagem
        std::string response_message = "ACK: " + message;
        
        // Envia a resposta ao cliente
        send(client_fd, response_message.c_str(), response_message.length(), 0);

        // Envia o log para o frontend
        json log_entry;
        log_entry["type"] = "received";
        log_entry["source"] = "client";
        log_entry["data"] = message;
        std::cout << log_entry.dump() << std::endl;
    }

    // 6. Fechar os sockets
    close(client_fd);
    close(server_fd);

    sendStatus("closed", "Conexão encerrada.");

    return 0;
}
