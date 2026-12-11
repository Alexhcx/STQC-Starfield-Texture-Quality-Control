# Revisão do STQC 3.1.2 — hotfix

Base: `master` em `2f32e8a`. Referência: revisão anterior C1–C15 e M1–M19.
Ambiente de validação: Windows x64, Starfield **1.16.244.0**, MSVC 14.52,
Papyrus Compiler 4.7.0.5 e Spriggit 0.41.0.

## Riscos que ainda precisam de validação

1. **Alta — locks do Streamline (M5, parcial).** `ReadGpuPoolTelemetrySEH`,
   `BoostHotSlabsResidencySEH` e `ExecuteRenderThreadDeepPurgeSEH` em
   `sfse/src/EngineHooks.cpp` ainda acessam alocadores sob `slMapLock`. Se outro
   caminho adquirir os locks na ordem inversa, a renderização pode parar. Copiar
   ponteiros crus e soltar o lock, como sugerido no PDF, não garante a vida dos
   alocadores. Antes de mudar essa ordem, confirmar como manter uma referência
   válida ou delegar o trabalho ao dono do alocador.
2. **Alta — callbacks de display atrasados.** `PollEmergencyPurge` deixa de
   aguardar a fila da thread principal após 4 s. `WriteDisplaySettingAndNotify`
   não cancela o callback já enfileirado. Num travamento longo, uma alteração
   temporária pode chegar depois da transição de estágio. O timeout da thread
   de renderização agora cancela pedidos pendentes; a fila principal é distinta.
   Testar atrasos em FG e upscaler antes de alterar o protocolo de confirmação.
3. **Média — encerramento e diagnóstico (C5/C6).** A CommonLibSF fixada no
   build declara `PauseMenu_QuitToDesktop::GetEventSource` com ID 0. O primeiro
   hotfix tentou resolvê-lo em `kPostDataLoad`, causando `REL/IDDB.cpp(459)`.
   O hotfix 2 exclui essa chamada na compilação quando o ID é zero. Nessa
   versão, os trabalhos não recebem a sinalização de saída pelo menu.
   O sampler opcional ainda
   suspende brevemente a thread para ler o endereço da instrução. Não faz
   unwind durante a suspensão. A referência DXGI é mantida até o fim do processo
   para evitar `Release` sob o loader lock.
4. **Compatibilidade — menu, saves e bibliotecas.** `GameplayOption.psc`
   oferece leitura, sem setter. Um save pode exibir seleções diferentes do INI
   até a próxima alteração pelo jogador. Atualizar DLL e BA2 juntos. Manter o
   ModKey publicado `stqc-v-3-1-2.esm` nas próximas versões evita que um save
   passe a depender de outro plugin. Não carregar dois nomes do ESM em paralelo.

## Conferência do PDF

| IDs | Resultado no hotfix |
|---|---|
| C1 | DLSS carregado encerra as buscas. Sem módulo, há até três novas tentativas por configuração estável e nova detecção se o upscaler ou FG mudar. |
| C2 | Removida a sequência `Evict`/`MakeResident` nos heaps da engine. Prioridade de residência e limpeza de blocos vazios continuam ativas. Folga no orçamento DXGI não garantiria a restauração. |
| C3, M3, M4 | Verificados acesso à tabela, limite de handles, ocupação do slot e instruções internas do renderizador. Os destinos originais são definidos antes do redirecionamento. |
| C4, M5 | Telemetria coletada na renderização. Tanto o log periódico quanto o fim do purge passam a ler uma cópia. Antes da primeira amostra os valores dos pools podem ser zero. Tick e purge usam exclusão sem espera. Risco de locks do Streamline descrito acima. |
| C5, C6 | Trabalhos gerenciados pelo pool do Windows em vez de threads destacadas. O diagnóstico mostra uma instrução por thread em vez da pilha completa. Limites acima. |
| C7, M7, M10 | O preset mais recente é restaurado após a evacuação. Purge, watchdog e redução temporária de velocidade usam o mesmo mutex para os campos compartilhados. O modo de menu restaura apenas o que o STQC mudou. Ultra respeita políticas 1–3 sem hooks. |
| C8, C11, C12, M11, M12 | A inicialização registra os eventos e verifica a DLL. Apenas alterações de opções STQC são mescladas, aplicadas e persistidas, sob exclusão mútua. Fallback de qualidade 2. Sucesso de `Apply` exige os 19 campos escritos ou aceitos para restauração. |
| C9, M8, M9, M13, M14 | Caminhos largos e logs UTF-8, BOM inicial, decimal por padrão e hexadecimal explícito, validação do número inteiro, nível de log do INI, acesso compartilhado aos settings e literais restritos ao namespace. |
| C10 | Não reproduzido nos fontes versionados lidos como UTF-8. Cabeçalhos do INI normalizados; traduções mantidas em Unicode. |
| C13–C15, M16 | `spriggit/` é a fonte do ESM; gerador UTF-8 com BOM, sem exclusão recursiva de fontes. Build nativo incremental com dependências públicas fixadas e opção offline. Papyrus, Spriggit e Archive2 executados sem scripts ou JSON privados. |
| M1, M2, M6 | Preservação de XMM0–5 e de RCX no primeiro stub, rollback em falha do conjunto de patches de degrade, borda de tecla, caminhos maiores, validação BA2 e contador de menu condicionado ao debug. |
| M15 | Parcial: extraídos `EngineSettings.h`, `ModulePath.h` e `hooks/CodeBuf.h`. A divisão completa dos subsistemas deve ser uma refatoração separada, com comparação em jogo. |
| M17–M19 | CMake, gerador e salvamento usam `Version::DISPLAY`. Autor e descrições corrigidos. Nome do ESM preservado por compatibilidade. Exportações locais ignoradas, sem exclusão de arquivos do usuário. |

**Achados adicionais corrigidos:** `bEnabled=0` é avaliado antes dos hooks e da
reserva de VRAM; o reset do contador de evicção compara o valor observado antes
de zerar; pedidos de renderização vencidos são retirados antes do próximo estágio.

## Evidência

- As **32 assinaturas** verificadas pelo instalador coincidiram com os bytes do
  `Starfield.exe` local em disco. Isso não verifica conflitos com outros hooks
  em memória, a ABI dos stubs em execução ou a sincronização da GPU.
- Build `Release` com FetchContent e `RelWithDebInfo` com dependências locais.
  Uma alteração isolada em `EngineHooks.cpp` recompilou só essa unidade e religou a DLL.
- `.\build-sfse.ps1 -Configuration Release -CheckConfig`: leitura com BOM, zeros
  à esquerda, hexadecimal, sufixo inválido, limites, 32 gravações por quatro
  threads, recarga e equivalência de hardlink NTFS. Também passou em diretório
  com caracteres chineses e cirílicos.
- Windows PowerShell 5.1 e PowerShell 7 produziram árvores YAML equivalentes.
  Build completo sem deploy: **3 PEX e 30 tabelas** no BA2. Verificados textos
  em português e russo no arquivo empacotado.
- `dumpbin /imports`: sem `dxgi.dll`, `d3d11.dll` ou `d3dcompiler_47.dll`.
  `VERSION.dll` permanece: `REL/Version.cpp` da CommonLib usa
  `GetFileVersionInfoSizeA`, `GetFileVersionInfoA` e `VerQueryValueA`.
  `/OPT:REF` não remove referências usadas. Proton não foi testado.

## Próxima validação em jogo

1. Usar um perfil de teste com a DLL e o BA2 do mesmo build. Alterar a
   qualidade no INI, carregar um save antigo, mudar somente o mip bias e
   confirmar no log e no INI que a qualidade manual foi preservada.
2. Em DLSS 3 stock, observar pelo menos 30 s e alternar FG. Conferir que a
   detecção volta a ocorrer na mudança, sem varreduras contínuas.
3. Acionar F10 fora do loading e mudar o preset durante o purge. Verificar a
   restauração de orçamento, velocidade, upscaler e FG e a ausência de falhas
   de dispositivo. Repetir com 3D previews, sem FG e com o watchdog desativado.
4. Comparar saída pelo menu e fechamento da janela com o diagnóstico ligado
   e desligado. Verificar que `bEnabled=0` não instala hooks nem reserva VRAM.
