import subprocess
import threading
import tkinter as tk
from tkinter import scrolledtext
import json
import os

class IPCFrontend:
    def __init__(self, root):
        self.root = root
        self.root.title("Simulador IPC")
        self.proc = None

        # Seleção do mecanismo
        self.method = tk.StringVar(value="pipes")
        tk.Label(root, text="Selecione o mecanismo:").pack()
        for m in ["pipes", "sockets", "shared_memory"]:
            tk.Radiobutton(root, text=m, variable=self.method, value=m).pack(anchor="w")

        # Campo de mensagem
        self.entry = tk.Entry(root, width=150)
        self.entry.pack(pady=10)
        tk.Button(root, text="Enviar", command=self.send_message).pack()

        # Log de mensagens
        self.log = scrolledtext.ScrolledText(root, width=200, height=30)
        self.log.pack(pady=10)

        # Botões de controle
        tk.Button(root, text="Iniciar Backend", command=self.start_backend).pack(side="left", padx=5)
        tk.Button(root, text="Parar Backend", command=self.stop_backend).pack(side="left", padx=5)

    def start_backend(self):
        if self.proc:
            self.log.insert(tk.END, "⚠ Backend já está em execução!\n")
            return
        cmd = r"C:\Users\augus\OneDrive\Área de Trabalho\TDE-1\backend\pipes\pipes.exe"
        #cmd = f"./backend/{self.method.get()}/app"  # ajustar caminho do executável
        if not os.path.exists(cmd):
            self.log.insert(tk.END, f"❌ Executável não encontrado: {cmd}\n")
            return

        self.proc = subprocess.Popen(
            cmd, shell=True, stdout=subprocess.PIPE, stdin=subprocess.PIPE, text=True
        )
        self.log.insert(tk.END, f"▶ Iniciando backend {self.method.get()}...\n")
        threading.Thread(target=self.read_output, daemon=True).start()

    def read_output(self):
        for line in self.proc.stdout:
            try:
                data = json.loads(line.strip())  # tenta ler como JSON
                self.log.insert(tk.END, f"[{self.method.get()}] {data}\n")
            except:
                self.log.insert(tk.END, f"[RAW] {line}\n")
            self.log.see(tk.END)

    def send_message(self):
        msg = self.entry.get()
        if self.proc and self.proc.stdin:
            self.proc.stdin.write(msg + "\n")
            self.proc.stdin.flush()
            self.log.insert(tk.END, f"➡ Enviado: {msg}\n")
        else:
            self.log.insert(tk.END, "⚠ Backend não está rodando!\n")

    def stop_backend(self):
        if self.proc:
            self.proc.terminate()
            self.log.insert(tk.END, f"⏹ Backend {self.method.get()} encerrado.\n")
            self.proc = None

# Execução da interface
if __name__ == "__main__":
    root = tk.Tk()
    app = IPCFrontend(root)
    root.mainloop()
