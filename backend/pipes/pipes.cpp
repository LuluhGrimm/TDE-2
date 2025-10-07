#include <windows.h>      // Inclui a API do Windows para manipulação de processos, pipes, etc.
#include <iostream>       // Para entrada e saída padrão (cin, cout, cerr)
#include <string>         // Para manipulação de strings
#include <vector>         // Para usar std::vector (buffer mutável para CreateProcessA)

// Função do processo filho: só lê mensagens e imprime com seu PID
int childProcess() {
    DWORD childPid = GetCurrentProcessId(); // Obtém o PID do processo filho
    std::string line;
    // Lê linhas da entrada padrão (que foi redirecionada para o pipe pelo pai)
    while (std::getline(std::cin, line)) {
        // Imprime a mensagem recebida, junto com o PID do filho
        std::cout << "[Filho] PID=" << childPid
            << " | Recebido: " << line << std::endl;
    }
    return 0; // Encerra o processo filho
}

// Função do processo pai: loop infinito de leitura do usuário e envio
int parentProcess(char* argv0) {
    DWORD parentPid = GetCurrentProcessId(); // Obtém o PID do processo pai

    // Estrutura de segurança para permitir herança de handles
    SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
    HANDLE hChildRead = nullptr;   // Handle de leitura do pipe (usado pelo filho)
    HANDLE hParentWrite = nullptr; // Handle de escrita do pipe (usado pelo pai)

    // Cria pipe anônimo (pai→filho)
    if (!CreatePipe(&hChildRead, &hParentWrite, &sa, 0)) {
        std::cerr << "Falha ao criar pipe pai→filho\n";
        return 1;
    }
    // Impede que o filho herde o handle de escrita (apenas leitura)
    SetHandleInformation(hParentWrite, HANDLE_FLAG_INHERIT, 0);

    // Prepara estrutura para redirecionar stdin do filho para o pipe
    STARTUPINFOA si{ sizeof(si) };
    si.dwFlags = STARTF_USESTDHANDLES; // Indica que handles customizados serão usados
    si.hStdInput = hChildRead;         // Redireciona stdin do filho para o pipe
    // Mantém stdout e stderr do filho apontando para o console atual
    si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError = GetStdHandle(STD_ERROR_HANDLE);

    PROCESS_INFORMATION pi{}; // Estrutura para informações do processo criado

    // Monta linha de comando para rodar o mesmo executável no modo "child"
    std::string cmd = std::string("\"") + argv0 + "\" child";
    std::vector<char> cmdline(cmd.begin(), cmd.end());
    cmdline.push_back('\0'); // Garante terminação nula

    // Cria o processo filho
    if (!CreateProcessA(
        nullptr,           // Nome do módulo (null = usa cmdline)
        cmdline.data(),    // Linha de comando (char* mutável)
        nullptr, nullptr,  // Segurança do processo/thread (default)
        TRUE,              // Herda apenas os handles autorizados
        0,                 // Flags de criação
        nullptr, nullptr,  // Ambiente e diretório de trabalho (default)
        &si, &pi           // Informações de inicialização e retorno
    )) {
        std::cerr << "Falha ao criar processo filho\n";
        return 1;
    }

    // Fecha a ponta de leitura do pipe no pai (não vai ler resposta)
    CloseHandle(hChildRead);

    // Loop contínuo de envio de mensagens do pai para o filho
    std::string msg;
    while (true) {
        std::cout << "[Pai] PID=" << parentPid;
        // Lê mensagem do usuário (até Enter ou EOF)
        if (!std::getline(std::cin, msg)) {
            // EOF (CTRL+Z no Windows) ou erro de leitura: encerra o loop
            break;
        }
        msg.push_back('\n'); // Adiciona quebra de linha para o filho ler corretamente
        DWORD written = 0;
        // Escreve a mensagem no pipe (enviando para o filho)
        if (!WriteFile(hParentWrite,
            msg.c_str(),
            static_cast<DWORD>(msg.size()),
            &written,
            nullptr)) {
            std::cerr << "[Pai] Erro ao enviar mensagem\n";
            break;
        }
    }

    // Limpeza de handles e espera do término do filho
    CloseHandle(hParentWrite);                // Fecha handle de escrita do pipe
    WaitForSingleObject(pi.hProcess, INFINITE); // Aguarda o filho terminar
    CloseHandle(pi.hProcess);                 // Fecha handle do processo filho
    CloseHandle(pi.hThread);                  // Fecha handle da thread do filho

    return 0; // Encerra o processo pai
}

int main(int argc, char* argv[]) {
    // Se o argumento for "child", executa como filho; senão, como pai
    if (argc > 1 && std::string(argv[1]) == "child") {
        return childProcess(); // Executa função do filho
    }
    return parentProcess(argv[0]); // Executa função do pai
}