<#
.SYNOPSIS
    Generates the minimal, zero-conflict STQC (Starfield Texture Quality Control) ESM YAML tree:
      - Zero vanilla overrides (Light Master + Localized)
      - 1 localized Gameplay Options Group (STQC_GPOG_Main)
      - 6 localized Gameplay Options (EN + PT-BR + RU + all official Starfield locales),
        pre-configured with safe 6-8 GB VRAM defaults (Low 1K)
      - 1 localized DLL-missing warning message
      - 1 ultra-thin StartGameEnabled Bridge Quest with Player ReferenceAlias
#>
[CmdletBinding()]
param(
    [ValidatePattern('^[A-Za-z0-9_-]+$')]
    [string]$PluginName = "STQC",
    [string]$OutputDir
)

$ErrorActionPreference = "Stop"

$modRoot = $PSScriptRoot
$srcDir  = if ($OutputDir) { $OutputDir } else { Join-Path $modRoot "spriggit" }
$modKey  = "${PluginName}.esm"
$header = Get-Content (Join-Path $modRoot 'sfse\src\Version.h') -Raw -Encoding UTF8
if ($header -notmatch 'DISPLAY\s*=\s*"([^"]+)"') { throw "Missing Version::DISPLAY" }
$version = $Matches[1]

$allLanguages = @(
    "German",
    "English",
    "Spanish",
    "French",
    "Italian",
    "Japanese",
    "Polish",
    "Portuguese_Brazil",
    "Russian",
    "ChineseSimplified"
)

function Format-YamlString([string]$val) {
    $escaped = $val.Replace("'", "''")
    return "'$escaped'"
}

function Format-LocalizedBlock([string]$en, [string]$ptbr, [string]$ru, [int]$indent = 0) {
    $pad = " " * $indent
    $sb = [System.Text.StringBuilder]::new()
    [void]$sb.AppendLine("${pad}TargetLanguage: English")
    [void]$sb.AppendLine("${pad}Values:")
    foreach ($lang in $allLanguages) {
        $text = switch ($lang) {
            "Portuguese_Brazil" { $ptbr }
            "Russian"           { $ru }
            default             { $en }
        }
        [void]$sb.AppendLine("${pad}- Language: $lang")
        if ($text.Contains("`n")) {
            [void]$sb.AppendLine("${pad}  String: >-")
            foreach ($line in ($text -split "`r?`n")) {
                if ($line -eq "") {
                    [void]$sb.AppendLine("")
                } else {
                    [void]$sb.AppendLine("${pad}    $line")
                }
            }
        } else {
            [void]$sb.AppendLine("${pad}  String: $(Format-YamlString $text)")
        }
    }
    return $sb.ToString().TrimEnd("`r", "`n")
}

function Write-Utf8NoBom([string]$path, [string]$content) {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $path) | Out-Null
    $utf8 = [System.Text.UTF8Encoding]::new($false)
    [System.IO.File]::WriteAllText($path, $content.Replace("`r`n", "`n") + "`n", $utf8)
}

function Write-GameplayOption {
    param(
        [string]$FormIdHex,
        [string]$EditorId,
        [string]$NameEn,
        [string]$NamePt,
        [string]$NameRu,
        [string]$DescHeaderEn,
        [string]$DescHeaderPt,
        [string]$DescHeaderRu,
        [int]$DefaultVal,
        [array]$Choices # array of @{ Val; NameEn; NamePt; NameRu; DescEn; DescPt; DescRu }
    )

    $maxVal = ($Choices | ForEach-Object { $_.Val } | Measure-Object -Maximum).Maximum
    $placeholders = ($Choices | ForEach-Object { "{$($_.Val)}" }) -join "`n`n"
    $fullDescEn = "$DescHeaderEn`n`n$placeholders"
    $fullDescPt = "$DescHeaderPt`n`n$placeholders"
    $fullDescRu = "$DescHeaderRu`n`n$placeholders"

    $sb = [System.Text.StringBuilder]::new()
    [void]$sb.AppendLine("FormKey: ${FormIdHex}:$modKey")
    [void]$sb.AppendLine("EditorID: $EditorId")
    [void]$sb.AppendLine("FormVersion: 581")
    [void]$sb.AppendLine("Name:")
    [void]$sb.AppendLine((Format-LocalizedBlock $NameEn $NamePt $NameRu 2))
    [void]$sb.AppendLine("Description:")
    [void]$sb.AppendLine((Format-LocalizedBlock $fullDescEn $fullDescPt $fullDescRu 2))
    [void]$sb.AppendLine("Data:")
    [void]$sb.AppendLine("  MutagenObjectType: FloatGameplayOptionData")
    [void]$sb.AppendLine("  Value1: $DefaultVal")
    [void]$sb.AppendLine("  Value2: $DefaultVal")
    [void]$sb.AppendLine("  Max: $maxVal")
    [void]$sb.AppendLine("  Step: 1")
    [void]$sb.AppendLine("Rewards:")

    foreach ($c in $Choices) {
        [void]$sb.AppendLine("- Description:")
        [void]$sb.AppendLine((Format-LocalizedBlock "{0}: $($c.DescEn)" "{0}: $($c.DescPt)" "{0}: $($c.DescRu)" 4))
        [void]$sb.AppendLine("  SettingValue: $($c.Val)")
        [void]$sb.AppendLine("  Name:")
        [void]$sb.AppendLine((Format-LocalizedBlock $c.NameEn $c.NamePt $c.NameRu 4))
        [void]$sb.AppendLine("  RewardValue: 0")
    }

    $outPath = Join-Path $srcDir "GameplayOptions\${EditorId} - ${FormIdHex}_$modKey.yaml"
    Write-Utf8NoBom $outPath $sb.ToString().TrimEnd("`r", "`n")
}

# ---------------------------------------------------------------------------
# 0. Overwrite only generated records. Never delete user-created YAML.
# ---------------------------------------------------------------------------
$meta = Join-Path $srcDir "spriggit-meta.json"
if ((Test-Path $meta) -and (Get-Content $meta -Raw | ConvertFrom-Json).ModKey -cne $modKey) {
    throw "Different ModKey in $srcDir. Use -OutputDir for an alternate plugin name."
}

# ---------------------------------------------------------------------------
# 1. spriggit-meta.json & RecordData.yaml (Light + Localized + Master)
# ---------------------------------------------------------------------------
Write-Utf8NoBom (Join-Path $srcDir "spriggit-meta.json") @"
{
  "PackageName": "Spriggit.Yaml.Starfield",
  "Version": "0.41.0",
  "Release": "Starfield",
  "ModKey": "$modKey"
}
"@

Write-Utf8NoBom (Join-Path $srcDir "RecordData.yaml") @"
SpriggitSource:
  PackageName: Spriggit.Yaml.Starfield
  Version: 0.41
ModKey: $modKey
GameRelease: Starfield
ModHeader:
  Flags:
  - Master
  - Localized
  - Light
  Version: 1
  FormVersion: 581
  Author: alexhcx
  Description: STQC
  MasterReferences:
  - Master: Starfield.esm
"@

# ---------------------------------------------------------------------------
# 2. Gameplay Options Group (000800)
# ---------------------------------------------------------------------------
$gpogYaml = @"
FormKey: 000800:$modKey
EditorID: STQC_GPOG_Main
FormVersion: 581
Name:
$(Format-LocalizedBlock 'STQC - Texture Quality Control' 'STQC - Controle de Qualidade de Texturas' 'STQC - Контроль качества текстур' 2)
Options:
  MutagenObjectType: GameplayOptionsGroupLeaf
  GameplayOptions:
  - 000801:$modKey
  - 000802:$modKey
  - 000803:$modKey
  - 000804:$modKey
  - 000805:$modKey
  - 000806:$modKey
"@
Write-Utf8NoBom (Join-Path $srcDir "GameplayOptionsGroups\STQC_GPOG_Main - 000800_$modKey.yaml") $gpogYaml

# ---------------------------------------------------------------------------
# 3. Gameplay Option 1: Texture Quality Preset (000801)
#    Default = 2 (Low 1K — safe default for 6-8 GB VRAM GPUs even in New Atlantis)
# ---------------------------------------------------------------------------
Write-GameplayOption `
    -FormIdHex "000801" `
    -EditorId "STQC_Opt_TextureQuality" `
    -NameEn "STQC: Texture Quality" `
    -NamePt "STQC: Qualidade das Texturas" `
    -NameRu "STQC: Качество текстур" `
    -DescHeaderEn "Controls Starfield's live Texture Streamer uniformly across all distances via native SFSE hooks. Default is Low (1K), calibrated for smooth 6-8 GB VRAM gameplay even in dense cities like New Atlantis. Changes apply live immediately." `
    -DescHeaderPt "Controla o Texture Streamer do Starfield de forma uniforme em todas as distâncias via hooks nativos SFSE. O padrão é Baixo (1K), calibrado para rodar fluido em GPUs de 6-8 GB de VRAM mesmo em cidades densas como New Atlantis. As mudanças atuam ao vivo." `
    -DescHeaderRu "Управляет потоковой загрузкой текстур Starfield равномерно на всех дистанциях через нативные хуки SFSE. По умолчанию — Низкое (1K), настроено для плавной игры на видеокартах с 6–8 ГБ видеопамяти даже в Нью-Атлантисе. Изменения применяются сразу." `
    -DefaultVal 2 `
    -Choices @(
        @{
            Val    = 0
            NameEn = "DYNAMIC (VANILLA)"
            NamePt = "DINÂMICO (VANILLA)"
            NameRu = "ДИНАМИЧЕСКОЕ (ВАНИЛЛА)"
            DescEn = "Restores Bethesda's exact default dynamic texture streamer values."
            DescPt = "Restaura exatamente os valores dinâmicos originais da Bethesda."
            DescRu = "Возвращает точные стандартные динамические настройки Bethesda."
        },
        @{
            Val    = 1
            NameEn = "VERY LOW (512px / 4 GB)"
            NamePt = "MUITO BAIXO (512px / 4 GB)"
            NameRu = "ОЧЕНЬ НИЗКОЕ (512px / 4 ГБ)"
            DescEn = "Maximum VRAM savings (512px Smart Cap while keeping signage, kiosks, posters and screens sharp at 1K). Best for 4 GB GPUs or extreme VRAM relief."
            DescPt = "Economia máxima de VRAM (limite inteligente de 512px mantendo placas, quiosques, cartazes e telas em 1K). Ideal para GPUs de 4 GB ou alívio extremo."
            DescRu = "Максимальная экономия VRAM (умный лимит 512px с сохранением чёткости вывесок, киосков и экранов в 1K). Подходит для карт с 4 ГБ."
        },
        @{
            Val    = 2
            NameEn = "LOW (1K / 6-8 GB — DEFAULT)"
            NamePt = "BAIXO (1K / 6-8 GB — PADRÃO)"
            NameRu = "НИЗКОЕ (1K / 6–8 ГБ — ПО УМОЛЧ.)"
            DescEn = "Recommended safe default for 6-8 GB VRAM GPUs (1K Smart Cap: caps only textures above 1K; up to 1K stay native Mip 0). Leaves generous VRAM headroom even in New Atlantis."
            DescPt = "Padrão seguro recomendado para GPUs de 6-8 GB (limite inteligente 1K: reduz apenas texturas acima de 1K; até 1K ficam nativas). Mantém ótima folga de VRAM até em New Atlantis."
            DescRu = "Рекомендуемый безопасный профиль для 6–8 ГБ (умный лимит 1K: ограничиваются только текстуры выше 1K, остальные остаются в оригинале). Оставляет запас VRAM даже в Нью-Атлантисе."
        },
        @{
            Val    = 3
            NameEn = "MEDIUM (2K / 8 GB VRAM)"
            NamePt = "MÉDIO (2K / 8 GB VRAM)"
            NameRu = "СРЕДНЕЕ (2K / 8 ГБ VRAM)"
            DescEn = "Balanced 2K Smart Cap (caps only 4K textures to 2K; up to 2K stay native Mip 0) for 8 GB VRAM GPUs. Sharper than 1K; may push VRAM harder in dense cities."
            DescPt = "Limite inteligente 2K (reduz apenas texturas 4K para 2K; até 2K ficam nativas) para GPUs de 8 GB. Mais nítido que 1K; pode exigir mais VRAM em cidades densas."
            DescRu = "Сбалансированный умный лимит 2K (снижает только 4K до 2K; до 2K остаются в оригинале) для карт на 8 ГБ. Чётче 1K, но может сильнее нагружать VRAM в городах."
        },
        @{
            Val    = 4
            NameEn = "HIGH (4K SAFE / 10-12 GB)"
            NamePt = "ALTO (4K SEGURO / 10-12 GB)"
            NameRu = "ВЫСОКОЕ (4K БЕЗОП. / 10–12 ГБ)"
            DescEn = "Full close-up 4K resolution (0 mip offset, standard distance curve) while strictly respecting GPU VRAM limits. Recommended for 10-12 GB+ VRAM."
            DescPt = "Resolução máxima 4K de perto (offset 0, curva de distância padrão), respeitando rigorosamente o limite de VRAM. Recomendado para 10-12 GB+ de VRAM."
            DescRu = "Полное разрешение 4K вблизи (сдвиг 0, стандартная кривая дистанции) с соблюдением лимита VRAM. Рекомендуется для 10–12 ГБ+."
        },
        @{
            Val    = 5
            NameEn = "ULTRA (4K+ / 16 GB+ SAFE)"
            NamePt = "ULTRA (4K+ / 16 GB+ SEGURO)"
            NameRu = "УЛЬТРА (4K+ / 16 ГБ+ БЕЗОП.)"
            DescEn = "Sharper mid-to-far range (-1 mip offset + 2x reach curve) while strictly obeying DXGI VRAM budget so 16-20 GB GPUs use 14-18 GB smoothly without overflowing."
            DescPt = "Maior nitidez a média/longa distância (-1 mip + curva 2x mais longa) respeitando o limite DXGI, aproveitando 14-18 GB em GPUs de 16-20 GB sem estourar a VRAM."
            DescRu = "Повышенная чёткость на средней и дальней дистанции (сдвиг -1 + удвоенная дальность) с соблюдением лимита DXGI — безопасно использует 14–18 ГБ на картах 16–20 ГБ."
        }
    )

# ---------------------------------------------------------------------------
# 4. Gameplay Option 2: Streaming Speed (000802)
#    Default = 0 (AUTO — Low +64/-512, Medium +48/-512 MB/iter)
# ---------------------------------------------------------------------------
Write-GameplayOption `
    -FormIdHex "000802" `
    -EditorId "STQC_Opt_StreamingSpeed" `
    -NameEn "STQC: Texture Streaming Speed" `
    -NamePt "STQC: Velocidade de Streaming" `
    -NameRu "STQC: Скорость стриминга текстур" `
    -DescHeaderEn "Sets how many megabytes of textures the streamer can load or evict per cycle (vanilla is 34 MB). AUTO uses +64 MB load / -512 MB fast eviction on the default 1K (6-8 GB) preset." `
    -DescHeaderPt "Define quantos megabytes de textura o streamer pode carregar ou liberar por ciclo (vanilla usa 34 MB). Em AUTO, o padrão 1K (6-8 GB) usa +64 MB para subir e -512 MB de evacuação rápida." `
    -DescHeaderRu "Задаёт объём текстур (в МБ), который стример может загрузить или выгрузить за цикл (в оригинале 34 МБ). В режиме АВТО профиль 1K (6–8 ГБ) использует +64 МБ на загрузку и -512 МБ на быструю выгрузку." `
    -DefaultVal 0 `
    -Choices @(
        @{
            Val    = 0
            NameEn = "AUTO (FOLLOWS PRESET)"
            NamePt = "AUTO (SEGUE O PRESET)"
            NameRu = "АВТО (ПО ПРЕСЕТУ)"
            DescEn = "Follows the active Texture Quality preset (+64/-512 MB on Low 1K, +48/-512 MB on Very Low and Medium, 34 MB on Vanilla, +256/-512 MB on High and Ultra)."
            DescPt = "Segue o preset de qualidade ativo (+64/-512 MB no Baixo 1K, +48/-512 MB no Muito Baixo/Médio, 34 MB no Vanilla, +256/-512 MB no Alto e Ultra)."
            DescRu = "Следует активному пресету (+64/-512 МБ для 1K, +48/-512 МБ для 512px/2K, 34 МБ для Ваниллы, +256/-512 МБ для Высокого и Ультра)."
        },
        @{
            Val    = 1
            NameEn = "VANILLA (34 MB/iter)"
            NamePt = "VANILLA (34 MB/ciclo)"
            NameRu = "ВАНИЛЛА (34 МБ/цикл)"
            DescEn = "Original conservative streaming rate (34 MB/iter). Minimal PCIe load, slower texture pop-in."
            DescPt = "Taxa conservadora original (34 MB/ciclo). Menor uso de banda PCIe, porém pop-in mais lento."
            DescRu = "Оригинальная консервативная скорость (34 МБ/цикл). Минимальная нагрузка на PCIe, но медленная подгрузка текстур."
        },
        @{
            Val    = 2
            NameEn = "FAST (+128 / -512 MB/iter)"
            NamePt = "RÁPIDO (+128 / -512 MB/ciclo)"
            NameRu = "БЫСТРАЯ (+128 / -512 МБ/цикл)"
            DescEn = "Balanced 8 GB speed (+128 MB load / -512 MB rapid VRAM eviction). Cuts pop-in nearly 4x and clears VRAM spikes in under a second."
            DescPt = "Velocidade equilibrada para 8 GB (+128 MB subida / -512 MB evacuação rápida). Reduz pop-in em ~4x e alivia picos de VRAM em menos de 1 segundo."
            DescRu = "Сбалансированная скорость для 8 ГБ (+128 МБ загрузка / -512 МБ быстрая очистка VRAM). Почти в 4 раза меньше подгрузки и мгновенное снятие пиков."
        },
        @{
            Val    = 3
            NameEn = "VERY FAST (+256 / -512 MB/iter)"
            NamePt = "MUITO RÁPIDO (+256 / -512 MB/ciclo)"
            NameRu = "ОЧЕНЬ БЫСТРАЯ (+256 / -512 МБ/цикл)"
            DescEn = "High-speed streaming (+256 MB load / -512 MB eviction). Ideal for fast NVMe SSDs and 10-12 GB+ GPUs."
            DescPt = "Streaming acelerado (+256 MB subida / -512 MB evacuação). Ideal para SSDs NVMe rápidos e GPUs de 10-12 GB+."
            DescRu = "Ускоренный стриминг (+256 МБ загрузка / -512 МБ выгрузка). Идеально для быстрых NVMe SSD и видеокарт 10–12 ГБ+."
        },
        @{
            Val    = 4
            NameEn = "INSTANT (512 MB/iter)"
            NamePt = "INSTANTÂNEO (512 MB/ciclo)"
            NameRu = "МГНОВЕННАЯ (512 МБ/цикл)"
            DescEn = "Maximum streaming throughput (512 MB/iter). Eliminates pop-in delay on high-end GPUs."
            DescPt = "Taxa máxima de streaming (512 MB/ciclo). Elimina atraso de pop-in em GPUs topo de linha."
            DescRu = "Максимальная пропускная способность (512 МБ/цикл). Устраняет задержки подгрузки на мощных видеокартах."
        }
    )

# ---------------------------------------------------------------------------
# 5. Gameplay Option 3: VRAM Budget Policy (000803)
#    Default = 0 (AUTO — resolves to Safe 8 GB VRAM: 768 MB free / 1280 MB target)
# ---------------------------------------------------------------------------
Write-GameplayOption `
    -FormIdHex "000803" `
    -EditorId "STQC_Opt_VramPolicy" `
    -NameEn "STQC: VRAM Budget Policy" `
    -NamePt "STQC: Política de Orçamento de VRAM" `
    -NameRu "STQC: Политика бюджета VRAM" `
    -DescHeaderEn "Controls how much free VRAM headroom Starfield guards to absorb menu spikes and prevent DX12 WDDM 1 FPS paging. AUTO applies Safe 8 GB headroom (768 MB reserve / 1280 MB target) on the default preset." `
    -DescHeaderPt "Controla quanta folga de VRAM o Starfield reserva para absorver picos de menu e evitar o bug de 1 FPS no DX12. Em AUTO, o padrão aplica margem Segura 8 GB (768 MB livre / 1280 MB alvo)." `
    -DescHeaderRu "Задаёт запас свободной VRAM для сглаживания пиков при открытии меню и защиты от падения до 1 FPS в DX12. В режиме АВТО применяется безопасный запас для 8 ГБ (резерв 768 МБ / цель 1280 МБ)." `
    -DefaultVal 0 `
    -Choices @(
        @{
            Val    = 0
            NameEn = "AUTO (FOLLOWS PRESET)"
            NamePt = "AUTO (SEGUE O PRESET)"
            NameRu = "АВТО (ПО ПРЕСЕТУ)"
            DescEn = "Follows the active Texture Quality preset (Safe 768/1280 MB on Low/Medium, 384/896 MB on High, High VRAM 16 GB+ Safe on Ultra, Vanilla 128/512 MB on Dynamic)."
            DescPt = "Segue o preset ativo (Segura 768/1280 MB no Baixo/Médio, 384/896 MB no Alto, Alta VRAM 16 GB+ Segura no Ultra, Vanilla 128/512 MB no Dinâmico)."
            DescRu = "Следует активному пресету (Безопасная 768/1280 МБ для 1K/2K, 384/896 МБ для Высокого, Высокая VRAM 16 ГБ+ для Ультра, 128/512 МБ для Ваниллы)."
        },
        @{
            Val    = 1
            NameEn = "CONSERVATIVE (4-6 GB)"
            NamePt = "CONSERVADORA (4-6 GB)"
            NameRu = "КОНСЕРВАТИВНАЯ (4–6 ГБ)"
            DescEn = "Maximum VRAM safety margin (1024 MB reserve / 1536 MB target). Best protection against stuttering on 4-6 GB GPUs or heavy 8 GB cities."
            DescPt = "Margem máxima de segurança (1024 MB livre / 1536 MB alvo). Melhor proteção contra engasgos em GPUs de 4-6 GB ou cidades pesadas em 8 GB."
            DescRu = "Максимальный запас безопасности (резерв 1024 МБ / цель 1536 МБ). Лучшая защита от фризов на картах 4–6 ГБ и в тяжёлых городах."
        },
        @{
            Val    = 2
            NameEn = "SAFE (8 GB VRAM)"
            NamePt = "SEGURA (8 GB VRAM)"
            NameRu = "БЕЗОПАСНАЯ (8 ГБ VRAM)"
            DescEn = "Tuned for 8 GB VRAM cards (768 MB reserve / 1280 MB target). Absorbs Pause/Inventory menu spikes without spilling into PCIe System RAM."
            DescPt = "Calibrada para GPUs de 8 GB de VRAM (768 MB livre / 1280 MB alvo). Absorve picos de abertura de menus sem estourar para a RAM do sistema."
            DescRu = "Настроена для видеокарт 8 ГБ (резерв 768 МБ / цель 1280 МБ). Поглощает пики меню без выгрузки в системную ОЗУ через PCIe."
        },
        @{
            Val    = 3
            NameEn = "AGGRESSIVE (10-12 GB)"
            NamePt = "AGRESSIVA (10-12 GB)"
            NameRu = "АГРЕССИВНАЯ (10–12 ГБ)"
            DescEn = "Tight VRAM margin (384 MB reserve / 768 MB target) with standard distance curve (~12-13 GB typical max). Great for 10-12 GB GPUs or lighter usage on larger cards."
            DescPt = "Margem reduzida (384 MB livre / 768 MB alvo) com curva de distância padrão (~12-13 GB máx.). Ótima para GPUs de 10-12 GB ou uso moderado em placas maiores."
            DescRu = "Небольшой запас (резерв 384 МБ / цель 768 МБ) со стандартной кривой дистанции (~12–13 ГБ макс.). Отлично подходит для карт 10–12 ГБ."
        },
        @{
            Val    = 4
            NameEn = "HIGH VRAM (16 GB+ SAFE)"
            NamePt = "ALTA VRAM (16 GB+ SEGURA)"
            NameRu = "ВЫСОКАЯ VRAM (16 ГБ+ БЕЗОП.)"
            DescEn = "Ideal middle ground for 16-24 GB GPUs (384 MB reserve / 640 MB target + 2x reach curve on High/Ultra). Safely fills 14-18 GB with sharper distant textures while strictly obeying DXGI limits."
            DescPt = "Meio-termo ideal para GPUs de 16-24 GB (384 MB livre / 640 MB alvo + curva 2x no Alto/Ultra). Aproveita 14-18 GB com texturas distantes mais nítidas sem estourar o limite DXGI."
            DescRu = "Идеальная середина для видеокарт 16–24 ГБ (резерв 384 МБ / цель 640 МБ + удвоенная дальность на Высоком/Ультра). Безопасно использует 14–18 ГБ без переполнения DXGI."
        },
        @{
            Val    = 5
            NameEn = "IGNORE LIMIT (24 GB+ / UNSAFE)"
            NamePt = "IGNORAR LIMITE (24 GB+ / RISCO)"
            NameRu = "БЕЗ ЛИМИТА (24 ГБ+ / РИСК)"
            DescEn = "Sets bIgnoreGPUBudget=1 (forces Mip 0 everywhere ignoring DXGI budget). WARNING: can overflow even 16-20 GB GPUs into 30 FPS or long hitches — use High VRAM (16 GB+ Safe) instead."
            DescPt = "Ativa bIgnoreGPUBudget=1 (força Mip 0 em tudo ignorando o limite DXGI). AVISO: pode estourar até GPUs de 16-20 GB (30 FPS ou travamentos) — prefira Alta VRAM (16 GB+ Segura)."
            DescRu = "Включает bIgnoreGPUBudget=1 (принудительный Mip 0 везде в обход DXGI). ВНИМАНИЕ: может переполнить даже 16–20 ГБ (падение до 30 FPS/фризы) — используйте Высокую VRAM (16 ГБ+)."
        }
    )

# ---------------------------------------------------------------------------
# 6. Gameplay Option 4: Texture Sharpness / Mip Bias (000804)
#    Default = 2 (SHARP -0.25 — crispness sweet spot for 1K-2K / 8 GB VRAM)
# ---------------------------------------------------------------------------
Write-GameplayOption `
    -FormIdHex "000804" `
    -EditorId "STQC_Opt_MipBias" `
    -NameEn "STQC: Texture Sharpness (Mip Bias)" `
    -NamePt "STQC: Nitidez de Textura (Mip Bias)" `
    -NameRu "STQC: Чёткость текстур (Mip Bias)" `
    -DescHeaderEn "Adjusts live per-frame texture mipmap sampling bias (fMipBiasOffset:Display). Negative values sample sharper mip levels; default -0.25 pairs cleanly with 1K-2K textures on 8 GB GPUs." `
    -DescHeaderPt "Ajusta ao vivo o desvio de amostragem de mipmap (fMipBiasOffset:Display) a cada frame. Valores negativos deixam texturas mais nítidas; o padrão -0.25 combina com texturas 1K-2K em GPUs de 8 GB." `
    -DescHeaderRu "Регулирует смещение выборки мип-уровней текстур в реальном времени (fMipBiasOffset:Display). Отрицательные значения повышают чёткость; значение -0.25 оптимально для 1K–2K на 8 ГБ." `
    -DefaultVal 2 `
    -Choices @(
        @{
            Val    = 0
            NameEn = "SOFT (+0.50)"
            NamePt = "SUAVE (+0.50)"
            NameRu = "МЯГКАЯ (+0.50)"
            DescEn = "Softer mipmap sampling (+0.50). Reduces shimmering at oblique angles and saves slight texture bandwidth."
            DescPt = "Amostragem mais suave (+0.50). Reduz cintilação em ângulos inclinados e alivia levemente a banda de textura."
            DescRu = "Более мягкая фильтрация (+0.50). Снижает мерцание под острыми углами и слегка разгружает пропускную способность."
        },
        @{
            Val    = 1
            NameEn = "DEFAULT (0.00)"
            NamePt = "PADRÃO (0.00)"
            NameRu = "СТАНДАРТНАЯ (0.00)"
            DescEn = "Vanilla neutral mipmap bias (0.00). Uses only the game/upscaler default bias."
            DescPt = "Desvio neutro original (0.00). Mantém apenas o valor padrão do jogo/upscaler."
            DescRu = "Нейтральное стандартное значение (0.00). Используется только базовое смещение игры/апскейлера."
        },
        @{
            Val    = 2
            NameEn = "SHARP — 8 GB DEFAULT (-0.25)"
            NamePt = "NÍTIDO — PADRÃO 8 GB (-0.25)"
            NameRu = "ЧЁТКАЯ — ПО УМОЛЧ. (-0.25)"
            DescEn = "Subtle extra crispness (-0.25). Enhances 1K-2K texture detail cleanly without harsh aliasing or shimmering."
            DescPt = "Nitidez extra sutil (-0.25). Realça detalhes em texturas 1K-2K de forma limpa, sem serrilhado ou cintilação excessiva."
            DescRu = "Аккуратное повышение чёткости (-0.25). Улучшает детализацию текстур 1K–2K без заметного мерцания."
        },
        @{
            Val    = 3
            NameEn = "VERY SHARP (-0.50)"
            NamePt = "MUITO NÍTIDO (-0.50)"
            NameRu = "ОЧЕНЬ ЧЁТКАЯ (-0.50)"
            DescEn = "Stronger mip sharpening (-0.50). Noticeably crisper mid-range surfaces."
            DescPt = "Nitidez mais forte (-0.50). Superfícies a média distância ficam visivelmente mais definidas."
            DescRu = "Более сильная резкость (-0.50). Заметно более чёткие поверхности на средней дистанции."
        },
        @{
            Val    = 4
            NameEn = "MAXIMUM (-0.75)"
            NamePt = "MÁXIMO (-0.75)"
            NameRu = "МАКСИМАЛЬНАЯ (-0.75)"
            DescEn = "Aggressive mip sharpening (-0.75). Maximum surface detail; may add subtle shimmer with aggressive upscaling."
            DescPt = "Nitidez agressiva (-0.75). Máximo detalhe de superfície; pode gerar leve cintilação com upscaling forte."
            DescRu = "Агрессивная чёткость (-0.75). Максимум деталей; при сильном апскейлинге возможно лёгкое мерцание."
        }
    )

# ---------------------------------------------------------------------------
# 7. Gameplay Option 5: 4K+ Texture Override (000805)
# ---------------------------------------------------------------------------
Write-GameplayOption `
    -FormIdHex "000805" `
    -EditorId "STQC_Opt_LargeTextureOverride" `
    -NameEn "STQC: 4K+ Texture Override" `
    -NamePt "STQC: Preservar texturas 4K+" `
    -NameRu "STQC: Сохранение текстур 4K+" `
    -DescHeaderEn "Let Starfield choose the detail level for textures with a side of 4096 pixels or more. Smaller textures follow your preset. VRAM usage may increase." `
    -DescHeaderPt "Deixa o Starfield escolher o nível de detalhe de texturas com pelo menos um lado de 4096 pixels ou mais. As menores seguem o perfil. O uso de VRAM pode aumentar." `
    -DescHeaderRu "Позволяет Starfield выбирать уровень детализации текстур со стороной от 4096 пикселей. Для меньших текстур действует профиль. Расход видеопамяти может возрасти." `
    -DefaultVal 1 `
    -Choices @(
        @{
            Val    = 0
            NameEn = "OFF"
            NamePt = "DESATIVADO"
            NameRu = "ВЫКЛ."
            DescEn = "Apply your texture quality preset everywhere."
            DescPt = "Aplica o perfil de qualidade de texturas em todos os locais."
            DescRu = "Выбранный профиль качества текстур действует везде."
        },
        @{
            Val    = 1
            NameEn = "SPACE ONLY (DEFAULT)"
            NamePt = "SÓ NO ESPAÇO (PADRÃO)"
            NameRu = "ТОЛЬКО В КОСМОСЕ (ПО УМОЛЧАНИЮ)"
            DescEn = "Allow native 4K and 8K detail in space. Your preset takes over again after landing."
            DescPt = "Permite detalhes nativos em 4K e 8K no espaço. O perfil volta a valer após o pouso."
            DescRu = "В космосе доступны исходные текстуры 4K и 8K. После посадки снова действует выбранный профиль."
        },
        @{
            Val    = 2
            NameEn = "ALWAYS"
            NamePt = "SEMPRE"
            NameRu = "ВСЕГДА"
            DescEn = "Exempt 4K+ textures from preset limits everywhere, including on planets."
            DescPt = "Remove os limites do perfil para texturas 4K+ em todos os locais, inclusive na superfície dos planetas."
            DescRu = "Текстуры 4K+ не ограничиваются профилем нигде, в том числе на поверхности планет."
        }
    )

# ---------------------------------------------------------------------------
# 7b. Gameplay Option 6: Texture Distance Reach (000806)
# ---------------------------------------------------------------------------
Write-GameplayOption `
    -FormIdHex "000806" `
    -EditorId "STQC_Opt_DistanceReach" `
    -NameEn "STQC: Texture Distance Reach" `
    -NamePt "STQC: Alcance de Texturas por Distância" `
    -NameRu "STQC: Дальность детализации текстур" `
    -DescHeaderEn "Controls how far from the camera textures stay at high resolution before dropping mip levels. Scales fLODDegradeDistance and fTextureDegradeScreenSize live." `
    -DescHeaderPt "Controla a que distância da câmera as texturas mantêm alta resolução antes de cair de mipmap. Ajusta fLODDegradeDistance e fTextureDegradeScreenSize em tempo real." `
    -DescHeaderRu "Управляет расстоянием от камеры, на котором текстуры сохраняют высокое разрешение до снижения мип-уровня." `
    -DefaultVal 0 `
    -Choices @(
        @{
            Val    = 0
            NameEn = "AUTO — FOLLOWS PRESET (DEFAULT)"
            NamePt = "AUTOMÁTICO — SEGUE O PERFIL (PADRÃO)"
            NameRu = "АВТО — ПО ПРОФИЛЮ (ПО УМОЛЧ.)"
            DescEn = "Uses the active preset/VRAM policy curve (1.0x standard, 2.0x on Ultra / High VRAM 16 GB+)."
            DescPt = "Usa a curva do perfil/política de VRAM ativo (1.0x padrão, 2.0x em Ultra / High VRAM 16 GB+)."
            DescRu = "Использует кривую выбранного профиля/VRAM (1.0x стандарт, 2.0x для Ultra / 16 ГБ+)."
        },
        @{
            Val    = 1
            NameEn = "ULTRA NEAR — EXTREME VRAM SAVINGS (0.35x)"
            NamePt = "ULTRA CURTO — ECONOMIA EXTREMA (0.35x)"
            NameRu = "СВЕРХБЛИЗКО — МАКС. ЭКОНОМИЯ VRAM (0.35x)"
            DescEn = "Degrades mid/far background textures ~65% earlier (4.4 / 8.8 / 17.5 / 35 m) while keeping close-up surfaces sharp. Best for tight 4-6 GB GPUs or heavy modded cities."
            DescPt = "Degrada texturas de média/longa distância ~65% mais cedo (4.4 / 8.8 / 17.5 / 35 m) mantendo o primeiro plano nítido. Ideal para GPUs de 4-6 GB ou cidades pesadas com mods."
            DescRu = "Снижает качество дальних текстур на ~65% раньше (4.4 / 8.8 / 17.5 / 35 м), сохраняя чёткость вблизи. Для карт 4–6 ГБ или тяжёлых городов с модами."
        },
        @{
            Val    = 2
            NameEn = "VERY NEAR — STRONG VRAM SAVINGS (0.50x)"
            NamePt = "MUITO CURTO — ECONOMIA FORTE (0.50x)"
            NameRu = "ОЧЕНЬ БЛИЗКО — СИЛЬНАЯ ЭКОНОМИЯ (0.50x)"
            DescEn = "Halves mid/far texture distance reach (6.25 / 12.5 / 25 / 50 m) for strong VRAM savings with crisp close-up detail. Great for 6-8 GB GPUs."
            DescPt = "Reduz pela metade o alcance de texturas distantes (6.25 / 12.5 / 25 / 50 m) com forte economia de VRAM e ótimo detalhe de perto. Ótimo para GPUs de 6-8 GB."
            DescRu = "Вдвое уменьшает дальность текстур (6.25 / 12.5 / 25 / 50 м) для ощутимой экономии VRAM при чётких объектах вблизи. Отлично для 6–8 ГБ."
        },
        @{
            Val    = 3
            NameEn = "NEAR — VRAM SAVINGS (0.65x)"
            NamePt = "CURTO — ECONOMIA DE VRAM (0.65x)"
            NameRu = "БЛИЗКО — ЭКОНОМИЯ VRAM (0.65x)"
            DescEn = "Degrades mid/far background textures ~35% earlier (8.1 / 16.2 / 32.5 / 65 m) while keeping close-up surfaces crisp. Balanced savings for 6-8 GB GPUs."
            DescPt = "Degrada texturas de média/longa distância ~35% mais cedo (8.1 / 16.2 / 32.5 / 65 m) mantendo o primeiro plano nítido. Economia equilibrada para GPUs de 6-8 GB."
            DescRu = "Снижает качество дальних текстур на ~35% раньше (8.1 / 16.2 / 32.5 / 65 м), сохраняя чёткость вблизи. Сбалансированная экономия для 6–8 ГБ."
        },
        @{
            Val    = 4
            NameEn = "BALANCED — VANILLA (1.0x)"
            NamePt = "EQUILIBRADO — VANILLA (1.0x)"
            NameRu = "СБАЛАНСИРОВАННО — СТАНДАРТ (1.0x)"
            DescEn = "Standard Starfield distance and screen-size curve (12.5 / 25 / 50 / 100 m)."
            DescPt = "Curva padrão de distância e tamanho em tela do Starfield (12.5 / 25 / 50 / 100 m)."
            DescRu = "Стандартная кривая дальности Starfield (12.5 / 25 / 50 / 100 м)."
        },
        @{
            Val    = 5
            NameEn = "FAR — EXTENDED SHARPNESS (1.5x)"
            NamePt = "LONGE — NITIDEZ ESTENDIDA (1.5x)"
            NameRu = "ДАЛЕКО — РАСШИРЕННАЯ ЧЁТКОСТЬ (1.5x)"
            DescEn = "Keeps high-detail textures 50% further away (18.8 / 37.5 / 75 / 150 m). Recommended for 10-12 GB GPUs."
            DescPt = "Mantém texturas detalhadas 50% mais longe (18.8 / 37.5 / 75 / 150 m). Recomendado para GPUs de 10-12 GB."
            DescRu = "Сохраняет чёткость текстур на 50% дальше (18.8 / 37.5 / 75 / 150 м). Рекомендуется для 10–12 ГБ VRAM."
        },
        @{
            Val    = 6
            NameEn = "ULTRA FAR — MAX DISTANCE (2.0x)"
            NamePt = "MUITO LONGE — ALCANCE MÁXIMO (2.0x)"
            NameRu = "ОЧЕНЬ ДАЛЕКО — МАКС. ДАЛЬНОСТЬ (2.0x)"
            DescEn = "Doubles full and mid-resolution reach (25 / 50 / 100 / 200 m). Recommended for 16 GB+ GPUs."
            DescPt = "Dobra o alcance em resolução máxima e média (25 / 50 / 100 / 200 m). Recomendado para GPUs de 16 GB+."
            DescRu = "Удваивает дальность высокого и среднего разрешения (25 / 50 / 100 / 200 м). Для 16 ГБ+ VRAM."
        }
    )

# ---------------------------------------------------------------------------
# 8. Localized Warning Message: DLL Missing (000810)
# ---------------------------------------------------------------------------
$msgDllMissing = @"
FormKey: 000810:$modKey
EditorID: STQC_Msg_DllMissing
FormVersion: 581
Description:
$(Format-LocalizedBlock '[STQC] STQC.dll is not loaded! Launch Starfield via sfse_loader.exe for Texture Quality Control.' '[STQC] STQC.dll não carregada! Inicie o Starfield pelo sfse_loader.exe para ativar o Controle de Texturas.' '[STQC] STQC.dll не загружен! Запустите Starfield через sfse_loader.exe для работы контроля качества текстур.' 2)
DisplayTime: 3
BNAM: 4294967295
"@
Write-Utf8NoBom (Join-Path $srcDir "Messages\STQC_Msg_DllMissing - 000810_$modKey.yaml") $msgDllMissing

# ---------------------------------------------------------------------------
# 9. Bridge Quest (000820) with Player ReferenceAlias
# ---------------------------------------------------------------------------
$questYaml = @"
FormKey: 000820:$modKey
EditorID: STQC_BridgeQuest
FormVersion: 581
VirtualMachineAdapter:
  Scripts:
  - Name: STQC_BridgeQuestScript
    Properties:
    - MutagenObjectType: ScriptObjectProperty
      Name: STQC_Opt_TextureQuality
      Object: 000801:$modKey
    - MutagenObjectType: ScriptObjectProperty
      Name: STQC_Opt_StreamingSpeed
      Object: 000802:$modKey
    - MutagenObjectType: ScriptObjectProperty
      Name: STQC_Opt_VramPolicy
      Object: 000803:$modKey
    - MutagenObjectType: ScriptObjectProperty
      Name: STQC_Opt_MipBias
      Object: 000804:$modKey
    - MutagenObjectType: ScriptObjectProperty
      Name: STQC_Opt_LargeTextureOverride
      Object: 000805:$modKey
    - MutagenObjectType: ScriptObjectProperty
      Name: STQC_Opt_DistanceReach
      Object: 000806:$modKey
    - MutagenObjectType: ScriptObjectProperty
      Name: STQC_Msg_DllMissing
      Object: 000810:$modKey
  Script:
    Name: ''
  Aliases:
  - Property:
      Name: ''
      Object: 000820:$modKey
      Alias: 0
    Scripts:
    - Name: STQC_BridgePlayerAlias
      Properties:
      - MutagenObjectType: ScriptObjectProperty
        Name: BridgeQuest
        Object: 000820:$modKey
Name:
$(Format-LocalizedBlock 'STQC Native SFSE Bridge' 'STQC Ponte Nativa SFSE' 'STQC Нативный мост SFSE' 2)
Data:
  Flags:
  - StartGameEnabled
  - StartsEnabled
  - RunOnce
  Unused: 0x000000
UnusedConditions: []
Aliases:
- MutagenObjectType: QuestReferenceAlias
  ID: 0
  Name: Player
  Flags: []
  ALFG: 0
  UniqueActor: 000007:Starfield.esm
  VoiceTypes: Null
"@
Write-Utf8NoBom (Join-Path $srcDir "Quests\STQC_BridgeQuest - 000820_$modKey\RecordData.yaml") $questYaml

Write-Host "[STQC] Generated clean Spriggit YAML tree for $modKey in $srcDir (EN + PT-BR + RU + all official locales)" -ForegroundColor Green
