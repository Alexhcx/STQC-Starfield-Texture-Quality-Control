# STQC — Histórico de alterações

## v3.1.2 — Hotfixes 1 a 4

Mudanças desde a v3.1.2 original (`2f32e8a`). Os pacotes são cumulativos.
O **Hotfix 4** inclui todas as correções anteriores. Para quem já usa o
Hotfix 3, a única mudança no pacote é a descrição exibida pelo ESM.

### Hotfix 4 — Descrição do mod

- A descrição exibida passou a ser apenas **STQC**. O gerador do ESM também usa esse texto.
- O nome `stqc-v-3-1-2.esm`, os registros do jogo, a DLL, o BA2 e o INI foram preservados.

### Hotfix 3 — Compatibilidade com OptiScaler

- O STQC reconhece o OptiScaler carregado com o nome original ou renomeado para `dxgi.dll`, `winmm.dll`, `d3d12.dll`, `dbghelp.dll`, `version.dll`, `wininet.dll`, `winhttp.dll` ou `nvngx.dll`.
- Para os nomes alternativos, o detector verifica o nome original ou o produto nos metadados da DLL. Isso evita confundir o OptiScaler com bibliotecas do Windows e outros mods.
- Um `OptiScaler.ini` ou uma DLL esquecida na pasta do jogo já não basta para indicar que o OptiScaler está ativo.
- A detecção aproveita a verificação existente de módulos. O log identifica o arquivo encontrado, por exemplo `optiscaler=true (dxgi.dll)`.
- O leitor de versões usa a `version.dll` do sistema mesmo quando o OptiScaler adota esse nome.

### Hotfix 2 — Correção de inicialização

- Corrigido o erro **`Invalid ID: 0`** introduzido no primeiro hotfix ao carregar os dados do jogo. O STQC ignora o evento opcional `PauseMenu_QuitToDesktop` quando a CommonLibSF não fornece um ID válido.
- A compilação agora verifica se o evento obrigatório de carregamento de saves tem um ID definido.

### Hotfix 1 — Estabilidade, texturas e configurações

#### GPU, VRAM e Emergency Purge

- Removida a retirada forçada de blocos de memória da GPU usados pela engine. O Deep Purge mantém a limpeza de blocos vazios e os ajustes de prioridade, reduzindo o risco de falhas do dispositivo.
- A leitura dos pools de memória passou para a thread de renderização. Os logs usam a última amostra disponível.
- O streaming e a limpeza profunda evitam executar operações incompatíveis ao mesmo tempo. Pedidos de limpeza que expiram antes de começar são descartados para impedir que rodem na etapa errada.
- O purge preserva novas atualizações da engine no contador de memória pendente de liberação.
- O watchdog, o purge e a redução temporária da velocidade de streaming passaram a coordenar as mudanças de orçamento. Se o jogador mudar de preset durante o purge, o STQC restaura o mais recente.
- Corrigida a leitura da tecla de emergência (`F10` por padrão) para evitar acionamentos indevidos ao manter a tecla pressionada.
- Com `bEnabled=0`, o STQC verifica a configuração antes de instalar os hooks ou reservar VRAM.

#### SmartCap, menus e upscalers

- O SmartCap valida os limites da tabela de texturas e confirma que a entrada está ocupada antes de acessá-la.
- O preset Ultra respeita as políticas de VRAM 1 a 3 mesmo quando os hooks de qualidade estão indisponíveis.
- A detecção do DLSS encerra as buscas quando encontra o módulo, inclusive no DLSS 3 original. Se ele estiver ausente, há até três novas tentativas por configuração. Alterar o upscaler ou a geração de quadros permite uma nova verificação.
- Ao desativar a proteção do upscaler nos menus, o STQC restaura apenas a configuração que ele próprio alterou.
- A leitura dos arquivos BA2 para identificar placas e quiosques ganhou validações e tratamento de falhas.

#### INI, opções de jogo e saves

- O `STQC.ini` define os valores iniciais. Carregar um save já não substitui automaticamente os ajustes manuais pelas opções antigas do menu.
- O Papyrus envia apenas as opções do STQC que mudaram. Alterar o mip bias, por exemplo, preserva a qualidade de textura definida no INI.
- Removida a sincronização duplicada na inicialização. Alterações simultâneas são processadas em sequência, com novas tentativas após falhas de aplicação ou gravação.
- A qualidade de reserva passou para **2 — Low (1K)**. O perfil só é considerado aplicado quando os 19 ajustes são aceitos.
- Melhorado o suporte a caminhos Unicode, arquivos UTF-8 com BOM e gravações simultâneas que preservam hardlinks NTFS.
- Valores numéricos usam decimal por padrão, aceitam hexadecimal com `0x` e rejeitam sufixos inválidos. O nível de log respeita `bDebugLog`.

#### Diagnóstico e código nativo

- Reforçadas as verificações das instruções do jogo antes da instalação dos hooks. Os destinos originais são registrados antes do redirecionamento.
- Os hooks de seleção de mip preservam registradores adicionais. Se a instalação falhar, o STQC tenta reverter o conjunto de alterações.
- A leitura de BA2 e o diagnóstico de travamentos passaram a usar o pool de threads do Windows. O STQC evita liberar o adaptador DXGI durante a desmontagem da DLL.
- O diagnóstico opcional `bFreezeStackSampler` registra o endereço da instrução de cada thread em vez de percorrer a pilha durante a suspensão. Continua desativado por padrão.
- O contador de diagnóstico de menus só é atualizado com o log de depuração ativo.

#### Traduções, distribuição e compilação

- Corrigidos os textos de velocidade automática em inglês, português brasileiro e russo: **Low +64 MB** e **Medium +48 MB** por ciclo, com liberação rápida de **512 MB**. A correção foi nos textos.
- Atualizados os comentários do INI, a documentação dos presets, os limites de VRAM nos menus e o autor do ESM (`alexhcx`).
- Os ZIPs dos hotfixes incluem `Data/` na raiz. O nome do ESM continua estável para preservar as referências dos saves.
- O build usa versões fixadas das dependências públicas, aceita fontes locais e permite recompilação incremental. A detecção do Visual Studio e o suporte a UTF-8 nos scripts foram atualizados.
- A geração do ESM e do BA2 dispensa scripts privados. O gerador atualiza `spriggit/` sem apagar pastas do usuário e verifica o nome do plugin antes de sobrescrever os registros.
- O empacotamento usa uma pasta temporária para evitar arquivos antigos. A instalação no jogo só ocorre com `-DeployToData`.
- Separados os utilitários de acesso às configurações da engine, caminhos, metadados de módulos e geração de código dos hooks. Exportações locais e dependências offline foram incluídas no `.gitignore`.
- Adicionado o teste `build-sfse.ps1 -CheckConfig` para leitura do INI, gravações concorrentes e preservação de hardlinks.

### Validação e limitações conhecidas

- No Starfield **1.16.244.0**, as 32 assinaturas verificadas coincidiram com o executável em disco. O build limpo da `master` após o merge passou nos testes do INI e produziu três scripts Papyrus e 30 tabelas de tradução. As 550 entradas localizadas correspondem às do Hotfix 3.
- O detector foi testado com o OptiScaler **0.9.5** renomeado e com DLLs do Windows. Esse teste não mede a estabilidade durante uma partida.
- Um save antigo pode exibir opções diferentes do INI até o jogador alterá-las. A API Papyrus disponível permite ler essas opções, mas não atualizar o menu diretamente.
- A versão atual da CommonLibSF não sinaliza a saída pelo evento opcional do menu. A sincronização interna do Streamline e atrasos prolongados nas tarefas de vídeo da thread principal ainda precisam de validação em jogo.

Detalhes técnicos e roteiro de testes: [Revisão do STQC 3.1.2](docs/revisao-3.1.2.md).
