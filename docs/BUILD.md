# Compilar em Windows x64

1. Instala Git, Visual Studio 2022 com desenvolvimento em C++, Windows SDK, LLVM com Clang e LLD, CMake 3.25 ou superior e Ninja. Instala Python 3.10 ou superior para gerar a geometria e os shaders. A distribuição usa também PowerShell. A opção BO2_NATIVE_RENDERER está ativa por omissão. Usa uma pasta de compilação nova para evitar opções antigas em cache.
2. Extrai a tua edição europeia para assets na raiz do projeto. Confirma que assets/default.xbe corresponde ao SHA-1 indicado no README.
3. Executa build.bat. O CMake obtém as dependências pela Internet. Mantém o ficheiro config/game.toml e o SDK adaptado. O resultado fica em out/build/release.
4. Executa release.bat para criar o pacote em dist. Para repetir, escolhe outra pasta com o argumento -OutputDirectory dist/teste2. Se usares um DXC externo, indica a pasta com as licenças em -VendorDirectory.
5. Antes de publicar, executa python scripts/verify-distribution.py . --kind source sobre a árvore Git preparada. O empacotamento verifica a pasta e o ZIP e escreve SHA256SUMS.txt.

Distribui apenas o ZIP auditado e a soma SHA-256. A pasta de compilação contém dados locais que devem ficar fora do repositório.
