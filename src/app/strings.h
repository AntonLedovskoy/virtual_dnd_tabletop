#pragma once

#include <array>
#include <string_view>

#include "core/ui_hint.h"

namespace dnd::strings {
inline constexpr std::string_view kSpellsTitle = "Заклинания";
inline constexpr std::string_view kChoiceClass = "Класс";
inline constexpr std::string_view kChoiceFeat = "Черта";
inline constexpr std::string_view kChoiceSpecies = "Вид";
inline constexpr std::string_view kChoiceSubclass = "Подкласс";
inline constexpr std::string_view kChoiceBackground = "Предыстория";
inline constexpr std::string_view kChoiceUsage =
    "Укажите один ID из библиотеки";
inline constexpr std::string_view kChoiceHint =
    "↑ ↓ — выбор   Enter — принять   Esc — отменить";
inline constexpr std::string_view kChoiceSkill = "Навыки класса";
inline constexpr std::string_view kChoiceAsi = "Повышения";
inline constexpr std::string_view kAsiTitle = "Повышение характеристик";
inline constexpr std::string_view kAsiRemaining = "Осталось очков";
inline constexpr std::string_view kAsiApply = "Применить";
inline constexpr std::string_view kAsiCancel = "Отмена";
inline constexpr std::string_view kAsiMinus = "−";
inline constexpr std::string_view kAsiPlus = "+";
inline constexpr std::string_view kAsiHint =
    "↑ ↓ — выбор   ← → — очки   Enter — применить   Esc — отменить";
inline constexpr std::string_view kChoiceNone = "Нет доступных вариантов";
inline constexpr std::string_view kChoiceCreate = "Новый персонаж";
inline constexpr std::string_view kChoiceInvalid = "Выбор недоступен";

// Строки интерфейса для игрока. Собраны в одном месте, чтобы будущая смена
// языка не требовала правок рендерера и логики приложения.
inline constexpr std::string_view kInitiative = "Инициатива";
inline constexpr std::string_view kRound = "раунд";
inline constexpr std::string_view kToken = "Токен";
inline constexpr std::string_view kName = "Имя";
inline constexpr std::string_view kOwner = "Владелец";
inline constexpr std::string_view kFree = "свободен";
inline constexpr std::string_view kHp = "HP";
inline constexpr std::string_view kXpShort = "XP";
inline constexpr std::string_view kXpMax = "макс.";
inline constexpr std::string_view kHitDiceShort = "КХ";
inline constexpr std::string_view kInitiativeShort = "Иниц.";
inline constexpr std::string_view kLevelShort = "Ур.";
inline constexpr std::string_view kKind = "Тип";
inline constexpr std::string_view kPlayer = "персонаж";
inline constexpr std::string_view kNpc = "NPC";
inline constexpr std::string_view kMonster = "монстр";
inline constexpr std::string_view kClaimHint = "C — забрать персонажа";
inline constexpr std::string_view kDmClaimHint = "C — взять персонажа DM";
inline constexpr std::string_view kOwnerDmLabel = "DM";
inline constexpr std::string_view kOwnerPlayerOnly =
    "Персонажа ведёт игрок; владельца меняет только /owner";
inline constexpr std::string_view kDmControlsMonsters =
    "Монстрами и NPC мастер управляет и без C";
inline constexpr std::string_view kClaimOnce =
    "Персонажа выбирают один раз, дальше назначает DM";
inline constexpr std::string_view kReleaseDmOnly =
    "Освободить персонажа может только DM";
inline constexpr std::string_view kMonsterOwnerDm =
    "Монстр всегда принадлежит DM; игроку нужен персонаж или /reveal";
inline constexpr std::string_view kColorDmOnly = "Цвет токена меняет только DM";
inline constexpr std::string_view kRenameDmOnly =
    "Переименовывает токен только DM";
inline constexpr std::string_view kYourToken = "это ваш персонаж";
inline constexpr std::string_view kDmSpawnHint =
    "P — персонаж, B — бестиарий, Del дважды — удалить";
inline constexpr std::string_view kDmCommandHint =
    "/rename | /owner | /maxhp | /damage | /heal | /rest | /fall | /aoe | "
    "/class | /subclass | /species | /background | /feat | /map | /portrait | "
    "/reveal | /unreveal | /xp | /time | /stabilize | "
    "/inspiration | /kick";
inline constexpr std::string_view kColorHint = "V — цвет";
// Нижняя подсказка собирается из этих кусков по контексту (core/ui_hint):
// общие клавиши, клавиши выбранного токена и добавки роли.
inline constexpr std::string_view kHintChat =
    "Enter — чат (↑/↓ история, /roll d20+5)";
inline constexpr std::string_view kHintHelp = "F1 — справка";
inline constexpr std::string_view kHintExitMenu = "Esc — выход в меню";
inline constexpr std::string_view kHintLog = "PgUp/PgDn — лог";
inline constexpr std::string_view kHintLogNewest = "End — к новым";
inline constexpr std::string_view kHintJournal = "F3 — журнал";
inline constexpr std::string_view kHintSelect = "ЛКМ — выбрать токен";
inline constexpr std::string_view kHintAttack =
    "A — атака цели под курсором (Alt+A — нокаут)";
inline constexpr std::string_view kHintWeapon = "Z — сменить оружие";
inline constexpr std::string_view kHintSave = "S — спасбросок";
inline constexpr std::string_view kHintInspiration = "H — вдохновение героя";
inline constexpr std::string_view kHintInitiative = "I — бросок инициативы";
inline constexpr std::string_view kHintSheet = "L — лист";
inline constexpr std::string_view kHintConditions = "K — состояния";
inline constexpr std::string_view kHintActions = "X — действия";
inline constexpr std::string_view kHintMoveRange = "M — дальность";
inline constexpr std::string_view kHintCrawl = "Ctrl+ЛКМ — ползти";
inline constexpr std::string_view kHintJump = "J — прыжок под курсором";
inline constexpr std::string_view kHintRuler = "Alt+ЛКМ — линейка";
inline constexpr std::string_view kHintAoe = "F — шаблон области";
inline constexpr std::string_view kHintBestiary = "B — бестиарий";
inline constexpr std::string_view kHintSpellbook = "U — книга заклинаний";
inline constexpr std::string_view kHintScenes = "Tab — сцены";
inline constexpr std::string_view kHintSpawn = "P — персонаж";
inline constexpr std::string_view kHintAdjust = "+/- — HP, [ ] — инициатива";
inline constexpr std::string_view kHintDelete = "Del дважды — удалить";
inline constexpr std::string_view kHintCombat = "T — бой";
inline constexpr std::string_view kHintComposition = "Shift+T — состав боя";
inline constexpr std::string_view kHintTurn = "G — следующий ход";
inline constexpr std::string_view kHintUndo = "Ctrl+Z — отмена";
inline constexpr std::string_view kAoeHint =
    "F — выйти | ЛКМ/курсор — место | ←/→ поворот | ↑/↓ размер | "
    "1–3 вид | , . ширина | Esc убрать";
inline constexpr std::string_view kAoeDmOnly =
    "Шаблон области ставит только DM";
inline constexpr std::string_view kRejected = "Отклонено: ";
inline constexpr std::string_view kCellNotExplored = "Клетка не разведана";
inline constexpr std::string_view kSelectToken = "Сначала выберите токен";
inline constexpr std::string_view kAttackNoTarget =
    "Наведите курсор на цель атаки";
inline constexpr std::string_view kAttackSelf = "Нельзя атаковать самого себя";
inline constexpr std::string_view kAttackOutOfReach = "Цель вне досягаемости";
inline constexpr std::string_view kAttackModes =
    "Нельзя одновременно преимущество и помеху";
inline constexpr std::string_view kKnockoutMeleeOnly =
    "Нокаут — только удар в ближнем бою";
inline constexpr std::string_view kNoInspiration =
    "У токена нет «Вдохновения героя»";
inline constexpr std::string_view kInspirationArmed =
    "Вдохновение уже ждёт следующего броска";
inline constexpr std::string_view kSelectTokenForCommand =
    "Сначала выберите токен для команды";
inline constexpr std::string_view kConnectionLost =
    "Связь потеряна, переподключение...";
inline constexpr std::string_view kConnectionRestored =
    "Связь с хостом восстановлена";
// Клиент без персонажа и без обзора видит чёрную карту: подсказка объясняет,
// что это не потеря связи, а туман войны.
inline constexpr std::string_view kNoVisionHint =
    "Нет обзора: попросите DM назначить персонажа или открыть карту";
inline constexpr std::string_view kLogScrolledPrefix = "Прокручено вверх: ";
inline constexpr std::string_view kLogScrolledSuffix = " стр. | End — к новым";

// Журнал стола: прошлые и текущая сессии из session.log с поиском.
inline constexpr std::string_view kLogHistoryTitle = "Журнал стола";
inline constexpr std::string_view kLogHistorySearch = "Поиск: ";
inline constexpr std::string_view kLogHistoryEmpty =
    "В session.log пока нет строк";
inline constexpr std::string_view kLogHistoryCount = "Строк: ";
inline constexpr std::string_view kLogHistoryFound = "Найдено: ";
inline constexpr std::string_view kLogHistoryOf = " из ";
inline constexpr std::string_view kLogHistorySessionPrefix = "=== сессия ";
inline constexpr std::string_view kLogHistorySessionSuffix = " ===";
inline constexpr std::string_view kLogHistoryHint =
    "Печать — поиск | Backspace — стереть | ↑ ↓ / PgUp PgDn / колесо — "
    "прокрутка | End — к новым | Esc — закрыть";

// Справка F1: общая часть и набор, зависящий от роли.
inline constexpr std::string_view kHelpTitle = "Справка по клавишам";
inline constexpr std::string_view kHelpCommonTitle = "Для всех";
inline constexpr std::string_view kHelpDmTitle = "Мастер (DM)";
inline constexpr std::string_view kHelpPlayerTitle = "Игрок";
inline constexpr std::string_view kHelpClose = "F1 или Esc — закрыть";
inline constexpr std::array<std::string_view, 23> kHelpCommon = {
    "Enter — чат и команды",
    "↑/↓ в пустом чате — история",
    "Tab/Shift+Tab — фокус по виджетам",
    "Поля: ←/→, Home/End, Ctrl+←/→ — слово",
    "Поля: Ctrl+A/C/X/V, Ctrl+Z — отмена",
    "Вне поля Ctrl+Z — отмена действия",
    "F1 — справка, Esc — закрыть",
    "Esc без режима — выход в меню",
    "В меню: Tab — вкладки, поля, кнопка",
    "В меню: Enter — нажать, ↑/↓ — кампании",
    "F3 — журнал стола, поиск и сессии",
    "ЛКМ — выбрать, перетащить, клик в списке",
    "Ctrl+ЛКМ — ползти, J — прыжок",
    "СКМ — панорама, колесо — зум",
    "Ctrl+= / Ctrl+- — масштаб",
    "Home — центрировать, Alt+ЛКМ — линейка",
    "PgUp/PgDn — лог, End — к новым",
    "A — атака: Shift+A преим., Ctrl+A помеха, Alt+A нокаут",
    "A в чужой ход — реакция по соседу",
    "S — спасбросок, I — инициатива, H — вдохновение",
    "K — состояния, L — лист (правит DM)",
    "X — действия, M — дальность",
    "Команды: /damage N, /heal N, /deathsave",
};
inline constexpr std::array<std::string_view, 2> kHelpPlayer = {
    "C — забрать персонажа под курсором",
    "/portrait файл.png — портрет своего персонажа",
};
inline constexpr std::array<std::string_view, 21> kHelpDm = {
    "P — персонаж под курсором",
    "C — взять/отпустить персонажа",
    "R — освободить персонажа",
    "Del дважды — удалить токен",
    "+/- — HP, [ ] — инициатива",
    "B — бестиарий, V — цвет",
    "Tab — сцены (только загрузка)",
    "T — бой, G — ход, Shift+T — состав",
    "F — шаблон, Shift+F — убрать",
    "F5 — сохранить, F9 — загрузить",
    "Ctrl+Z — отменить действие DM",
    "Команды: /rename, /owner, /maxhp, /kick, /inspiration",
    "/rest N — короткий, /longrest — длинный",
    "/fall N — падение, /time 10 — время",
    "Enter в F и /aoe 2d6 15 — урон по области",
    "/map — подложка (M в редакторе)",
    "/portrait файл.png — портрет токена",
    "/reveal, /unreveal, /reveal off — обзор",
    "/xp 300 — опыт (all — всей партии)",
    "/check восприятие 15 — проверка",
    "/deathsave, /stabilize — Медицина КС 10",
};

inline constexpr std::string_view kWindowTitle = "Виртуальный стол для D&D";
inline constexpr std::string_view kMenuTitle = "DND";
inline constexpr std::string_view kMenuSubtitle = "Виртуальный стол";
inline constexpr std::string_view kHostTab = "Хост";
inline constexpr std::string_view kJoinTab = "Игрок";
inline constexpr std::string_view kStartHost = "Начать игру";
inline constexpr std::string_view kConnect = "Подключиться";
inline constexpr std::string_view kAddress = "Адрес хоста";
inline constexpr std::string_view kPort = "Порт";
inline constexpr std::string_view kPlayerName = "Имя";
inline constexpr std::string_view kPassword = "Пароль";
inline constexpr std::string_view kPasswordOptional = "Пароль (необязательно)";
inline constexpr std::string_view kHostAddress = "Адрес для друзей:";
inline constexpr std::string_view kCampaignScene = "Сцена: ";
inline constexpr std::string_view kCampaignSceneCount = "сцен: ";
inline constexpr std::string_view kCampaignFile = "Кампания: ";
inline constexpr std::string_view kCampaignHint =
    "↑ ↓ — выбрать кампанию | клик по строке — следующая";
inline constexpr std::string_view kPartyLabel = "Партия: ";
inline constexpr std::string_view kPartyNone = "нет — начнётся новая";
inline constexpr std::string_view kPartyNew = "новая";
inline constexpr std::string_view kPartyContinued = "продолжение, сцен ";
inline constexpr std::string_view kPartyMismatch = "от другой версии кампании";
inline constexpr std::string_view kPartyHint =
    "N — новая партия | R — сбросить сцену к кампании";
inline constexpr std::string_view kPartyMismatchHint =
    "клик по строке — принять партию или начать новую";
// Диалог партии от другой версии кампании в меню хоста.
inline constexpr std::string_view kPartyDialogTitle =
    "Партия от другой версии кампании";
inline constexpr std::string_view kPartyDialogBody =
    "Примите партию, чтобы продолжить её в текущей кампании, или начните "
    "новую — прогресс партии пропадёт.";
inline constexpr std::string_view kPartyDialogAccept = "Принять";
inline constexpr std::string_view kPartyDialogNew = "Начать новую";
inline constexpr std::string_view kPartyDialogHint =
    "Tab — кнопка | Enter — выбрать | Esc — закрыть";
inline constexpr std::string_view kNewPartyConfirm =
    "N ещё раз — новая партия; текущая партия пропадёт";
inline constexpr std::string_view kNewPartyStarted = "Начата новая партия";
inline constexpr std::string_view kPartyAccepted = "Партия принята";
inline constexpr std::string_view kSceneReset = "Сцена сброшена к кампании";
inline constexpr std::string_view kSceneNotInCampaign =
    "Этой сцены нет в кампании";
inline constexpr std::string_view kSceneAlreadyTemplate =
    "Сцена уже взята из кампании";
inline constexpr std::string_view kPartySaveFailed =
    "Не удалось сохранить партию";
inline constexpr std::string_view kPartyReadFailed =
    "Не удалось прочитать партию ";
inline constexpr std::string_view kPartyMismatchBlocked =
    "Партия от другой версии кампании: выберите в диалоге по строке партии";
inline constexpr std::string_view kPartyMissing = "Сохранённой партии ещё нет";
inline constexpr std::string_view kPartyLoaded = "Партия загружена";
inline constexpr std::string_view kPartyRolledBack =
    "Партия удалила все сцены — вернулись к кампании";
inline constexpr std::string_view kPartyMismatchInGame =
    "Партия от другой версии кампании";
inline constexpr std::string_view kPartyNeedsDecision =
    "Сначала выберите партию: A — принять, N — новая";
inline constexpr std::string_view kNoAddress = "IP не определён";
// Подсказка должна помещаться в одну строку панели меню шириной 560 px:
// перенос на вторую строку выталкивал статус за нижнюю границу панели.
inline constexpr std::string_view kFirewallHint =
    "Порт: Windows Firewall и роутер; для интернета — публичный IP.";
inline constexpr std::string_view kTabHint =
    "Tab — виджет | ← → — каретка | Enter — продолжить";
inline constexpr std::string_view kConnecting = "Подключение...";
inline constexpr std::string_view kPlayers = "Игроки";

// Версия и протокол на вкладке хоста и баннер обновления в меню.
inline constexpr std::string_view kVersionLabel = "Версия ";
inline constexpr std::string_view kProtocolLabel = "протокол ";
inline constexpr std::string_view kUpdateAvailable = "Доступна версия ";
inline constexpr std::string_view kUpdateDownloading = "Загрузка обновления";
// Несколько файлов (exe плюс ассеты): «Загрузка обновления» с номером файла
// уже не влезает в полосу — берём короткую подпись.
inline constexpr std::string_view kUpdateDownloadingFile = "Загрузка";
inline constexpr std::string_view kUpdateReady = "Скачано: ";
inline constexpr std::string_view kUpdateAction = "Обновить и перезапустить";
inline constexpr std::string_view kUpdateRestart = "Перезапустить";
inline constexpr std::string_view kUpdateManual = "Скачать в браузере";
inline constexpr std::string_view kUpdateRetry = "Повторить";
inline constexpr std::string_view kUpdateLater = "Позже";
inline constexpr std::string_view kUpdateBusy = "Загрузка...";
inline constexpr std::string_view kUpdateFailed = "Ошибка обновления";
inline constexpr std::string_view kUpdateSession =
    " — обновление после выхода в меню";

// Диалог несовпадения версий: хост отверг подключение по протоколу.
inline constexpr std::string_view kMismatchTitle = "Версии не совпадают";
inline constexpr std::string_view kMismatchMine = "У вас: ";
inline constexpr std::string_view kMismatchHost = "У хоста: ";
inline constexpr std::string_view kMismatchLatest = "Последняя версия: ";
inline constexpr std::string_view kMismatchLatestUnknown = "неизвестна";
inline constexpr std::string_view kMismatchAdviceUpdateMine =
    "Обновите игру: ваша сборка старше хоста.";
inline constexpr std::string_view kMismatchAdviceUpdateHost =
    "Хост на старой версии — попросите DM обновиться.";
inline constexpr std::string_view kMismatchAdviceNewer =
    "Есть более новая версия — обновите игру.";
inline constexpr std::string_view kMismatchAdviceUpToDate =
    "Номера версий совпали, а протоколы разные: сборки отличаются.";
inline constexpr std::string_view kMismatchAdviceUnknown =
    "Последнюю версию узнать не удалось — проверьте вручную.";
inline constexpr std::string_view kMismatchReleases = "Страница релизов";
inline constexpr std::string_view kMismatchClose = "Закрыть";
inline constexpr std::string_view kMismatchHint = "Esc — закрыть";
inline constexpr std::string_view kAlreadyRunning =
    "Игра уже запущена из этой папки. Закройте её и попробуйте снова.";

// Подтверждение возврата в стартовое меню.
inline constexpr std::string_view kExitMenuTitle = "Выйти в меню?";
inline constexpr std::string_view kExitMenuHost =
    "Все игроки будут отключены. Кампания сохранится.";
inline constexpr std::string_view kExitMenuClient =
    "Соединение с хостом будет разорвано.";
inline constexpr std::string_view kExitMenuExit = "Выйти в меню";
inline constexpr std::string_view kExitMenuStay = "Остаться";

inline constexpr std::string_view kEditorTab = "Карта";
inline constexpr std::string_view kOpenEditor = "Открыть редактор";
inline constexpr std::string_view kEditorTitle = "Редактор карты";
inline constexpr std::string_view kEditorDescription =
    "Создайте карту, расставьте стены, рельеф, персонажей и монстров.";
inline constexpr std::string_view kEditorSize = "Размер";
inline constexpr std::string_view kEditorBrush = "Кисть";
inline constexpr std::string_view kEditorMap = "Карта";
inline constexpr std::string_view kEditorMapOf = "из";
inline constexpr std::string_view kEditorNoMap = "не выбрана";
inline constexpr std::string_view kBrushWall = "стена";
inline constexpr std::string_view kBrushFloor = "пол";
inline constexpr std::string_view kBrushTree = "дерево";
inline constexpr std::string_view kBrushWater = "вода";
inline constexpr std::string_view kBrushPit = "пропасть";
inline constexpr std::string_view kBrushLava = "лава";
inline constexpr std::string_view kBrushRoad = "дорога";
inline constexpr std::string_view kBrushSwamp = "болото";
inline constexpr std::string_view kBrushBrush = "заросли";
inline constexpr std::string_view kBrushSnow = "снег";
inline constexpr std::string_view kBrushMud = "грязь";
inline constexpr std::string_view kBrushLight = "свет клетки";
inline constexpr std::string_view kBrushObscurement = "затемнение";
inline constexpr std::string_view kBrushLightClear = "свет сцены";
inline constexpr std::string_view kInspectorTitle = "Клетка";
inline constexpr std::string_view kInspectorHint =
    "Tab — поле | стрелки — значение | Enter — применить | Esc — закрыть";
inline constexpr std::string_view kInspectorApplied =
    "Свойства клетки обновлены";
inline constexpr std::string_view kInspectorWater = "Вода";
inline constexpr std::string_view kInspectorCurrent = "Течение";
inline constexpr std::string_view kInspectorCurrentStrength = "Сила течения";
inline constexpr std::string_view kInspectorHazard = "Урон";
inline constexpr std::string_view kInspectorRoad = "Дорога";
inline constexpr std::string_view kInspectorClimb = "Лазание";
inline constexpr std::string_view kInspectorSlippery = "Скользко (КС)";
inline constexpr std::string_view kInspectorCoverSide = "Укрытие: сторона";
inline constexpr std::string_view kInspectorCoverLevel = "Укрытие: уровень";
inline constexpr std::string_view kInspectorLight = "Свет";
inline constexpr std::string_view kInspectorObscurement = "Затемнение";
inline constexpr std::string_view kInspectorNo = "нет";
inline constexpr std::string_view kInspectorYes = "да";
inline constexpr std::string_view kEditorSizeHint =
    "[ / ] — ширина карты, - / = — высота";
inline constexpr std::string_view kEditorMouseHint =
    "ЛКМ — рисовать, по токену — выбрать и перетащить, с зажатой — вести "
    "кисть (не поверх токена) | ПКМ — стереть, по токену дважды — удалить | "
    "СКМ — панорама | колесо — зум";
inline constexpr std::string_view kEditorKeyHint =
    "1–6 — кисть | 7 — дорога | 8 — трудная местность | 9 — свет клетки, "
    "Shift+9 — затемнение, 0 — сброс | F4 — свет сцены | G — свойства "
    "клетки | P — персонаж | B — бестиарий | V — цвет | L — лист | "
    "R — имя токена | M — подложка | Tab — карты | F2 — панель | "
    "F5 — сохранить | F9 — загрузить | Enter — играть | Esc — меню";
inline constexpr std::string_view kEditorAmbientLight = "Свет сцены: ";
inline constexpr std::string_view kEditorScenesHint =
    "↑ ↓ — выбрать | Enter — открыть | 1–9 — карта | N — новая из этой "
    "карты | R — переименовать | Del — удалить | F5 — сохранить | "
    "Esc — закрыть";
inline constexpr std::string_view kEditorSceneOpened = "Открыта сцена: ";
inline constexpr std::string_view kEditorSceneCreated = "Создана сцена: ";
inline constexpr std::string_view kEditorSceneRenamed = "Карта переименована: ";
inline constexpr std::string_view kEditorSceneDeleted = "Карта удалена: ";
inline constexpr std::string_view kEditorLastScene =
    "Нельзя удалить последнюю карту";
inline constexpr std::string_view kEditorTokenDeleteConfirm =
    "ПКМ ещё раз в течение 3 секунд — удалить токен";
inline constexpr std::string_view kEditorTokenDeleted = "Токен удалён";
inline constexpr std::string_view kEditorTokenNameLabel = "Новое имя токена: ";
inline constexpr std::string_view kEditorTokenNameEmpty =
    "Имя токена не может быть пустым";
inline constexpr std::string_view kEditorTokenRenamed = "Токен переименован: ";
inline constexpr std::string_view kEditorTokenColorChanged =
    "Цвет токена изменён";
inline constexpr std::string_view kEditorSheetSaved = "Лист сохранён: ";
inline constexpr std::string_view kEditorBackgroundLabel = "Подложка: ";
inline constexpr std::string_view kEditorBackgroundHint =
    "файл.png, off, opacity 60 или scale 150";
inline constexpr std::string_view kEditorBackgroundInvalid =
    "Не понял: файл.png, off, opacity 60 или scale 150";
inline constexpr std::string_view kEditorBackgroundSet = "Подложка: ";
inline constexpr std::string_view kEditorBackgroundCleared = "Подложка убрана";
inline constexpr std::string_view kEditorSceneSaved = "Сцена сохранена";
inline constexpr std::string_view kEditorSceneLoaded = "Сцена загружена";
inline constexpr std::string_view kEditorSceneMissing =
    "Файл сцены не найден или повреждён";

inline constexpr std::string_view kSheetTitle = "Лист";
inline constexpr std::string_view kSheetMainTitle = "Основное";
inline constexpr std::string_view kSheetAbilityTitle = "Характеристики";
inline constexpr std::string_view kSheetAc = "КД";
inline constexpr std::string_view kSheetSpeed = "Скорость, м";
inline constexpr std::string_view kSheetSwim = "Плавание, м";
inline constexpr std::string_view kSheetClimb = "Лазание, м";
inline constexpr std::string_view kSheetAttack = "Бонус атаки";
inline constexpr std::string_view kSheetSave = "Спасбросок (все)";
inline constexpr std::string_view kSheetInitiative = "Бонус инициативы";
inline constexpr std::string_view kSheetTempHp = "Временные HP";
inline constexpr std::string_view kSheetHitDie = "Кость хитов (d6–d12)";
inline constexpr std::string_view kSheetCon = "Мод. Телосложения";
inline constexpr std::string_view kSheetRange = "Дальность атаки";
inline constexpr std::string_view kSheetDarkvision = "Тёмное зрение, м";
inline constexpr std::string_view kSheetMaxHp = "Макс. HP";
inline constexpr std::string_view kSheetAutoHp = "Авто HP (да/нет)";
inline constexpr std::string_view kSheetHitDiceCount = "Костей (0 — ур.)";
inline constexpr std::string_view kSheetResist =
    "Сопротивления (через запятую)";
inline constexpr std::string_view kSheetVulnerable = "Уязвимости";
inline constexpr std::string_view kSheetImmune = "Иммунитеты";
inline constexpr std::string_view kSheetProficiency = "Мастерство";
inline constexpr std::string_view kSheetPerLevel = "HP за уровень";
inline constexpr std::string_view kSheetLevel = "Уровень";
inline constexpr std::string_view kSheetXp = "Опыт";
inline constexpr std::string_view kConditions = "Состояния";
inline constexpr std::string_view kConditionsHint =
    "↑↓ — выбор | Пробел — вкл/выкл | T — своё | Esc — закрыть";
inline constexpr std::string_view kConditionsPanelHint =
    "Пробел — вкл/выкл | Shift+Пробел — до снятия | ↑↓ — выбор";
inline constexpr std::string_view kConditionsPanelHint2 =
    "T — своё | C — КС | S — источник под курсором | − — истощение";
inline constexpr std::string_view kConditionsPanelHint3 =
    "1–9 — первые девять | 0 — очистить | Esc — закрыть";
inline constexpr std::string_view kConditionsViewHint =
    "Только просмотр, состояния меняет DM | Esc — закрыть";
inline constexpr std::string_view kConditionDcPrompt = "КС (0–30): ";
inline constexpr std::string_view kConditionCustomPrompt = "Своё состояние: ";
inline constexpr std::string_view kConditionDcNeedActive =
    "Сначала включите состояние";
inline constexpr std::string_view kConditionSourcePrompt = "Источник: ";
inline constexpr std::string_view kConditionSourceCleared =
    "Источник состояния снят";
inline constexpr std::string_view kConditionExhaustionMax =
    "Уровень истощения уже 6: персонаж мёртв";
// Панель действий хода: список 2024 и подсказки о счётчиках.
inline constexpr std::string_view kActionsTitle = "Действия";
inline constexpr std::string_view kActionsHint =
    "1–9 — потратить действие | Esc — закрыть";
inline constexpr std::string_view kActionsNoAccess =
    "Действиями управляет владелец токена";
inline constexpr std::string_view kActionAvailable = "Действие доступно";
inline constexpr std::string_view kActionSpent = "Действие потрачено";
inline constexpr std::string_view kActionNotTurn =
    "Сейчас не ваш ход — доступна только реакция";
inline constexpr std::string_view kActionCounter = "Действие";
inline constexpr std::string_view kActionBonus = "Бонусное действие";
inline constexpr std::string_view kActionBonusShort = "Бонус";
inline constexpr std::string_view kActionReaction = "Реакция";
inline constexpr std::string_view kCounterAvailable = "есть";
inline constexpr std::string_view kCounterSpent = "потрачено";
inline constexpr std::string_view kActionDashBonus = "Рывок: ещё ";
inline constexpr std::array<std::string_view, 9> kActionNames = {
    "Рывок",         "Отход", "Уклонение", "Помощь",
    "Скрыться",      "Поиск", "Изучение",  "Использовать предмет",
    "Подготовиться",
};
inline constexpr std::array<std::string_view, 9> kActionNotes = {
    "дополнительное движение",
    "движение без атак по возможности",
    "атаки по вам с помехой",
    "преимущество союзнику под курсором",
    "проверка Скрытности против КС 15",
    "Восприятие: заметить скрытных",
    "вспомнить сведения",
    "применить предмет",
    "отложить действие за реакцию",
};
inline constexpr std::string_view kMovementLeft = "Осталось хода";
inline constexpr std::string_view kMovementOf = "из";
inline constexpr std::string_view kMovementFree =
    "Вне боя запас движения не тратится";
inline constexpr std::string_view kSheetDamage = "Урон";
inline constexpr std::string_view kSheetNotes = "Заметки";
inline constexpr std::string_view kSheetSkill = "Проверки";
inline constexpr std::string_view kSheetProficiencies = "Владения навыками";
inline constexpr std::string_view kSheetConDerived = "Мод. Тел. (из хар.)";
inline constexpr std::string_view kSheetSkillDerived = "Проверки (из хар.)";
inline constexpr std::string_view kSheetAbilityMode = "По характеристикам";
inline constexpr std::string_view kSheetSaveProficiencies =
    "Владения спасбросками";
inline constexpr std::string_view kSheetModifiers = "Модификаторы";
inline constexpr std::string_view kSheetSpellDc = "КС заклинаний";
inline constexpr std::string_view kSheetPassive = "Пассивное Восприятие";
inline constexpr std::string_view kSheetCarry = "Перенос";
inline constexpr std::string_view kSheetJump = "Прыжок с разбега";
inline constexpr std::string_view kSheetPounds = "фунтов";
inline constexpr std::string_view kSheetFeet = "футов";
inline constexpr std::string_view kStateHidden = "Скрыт";
inline constexpr std::string_view kStateReadied = "Готовность";
inline constexpr std::string_view kStateHelped = "Помощь";
inline constexpr std::string_view kStateBloodied = "Окровавлен";
inline constexpr std::string_view kStateInspiration = "Вдохновение героя";
inline constexpr std::string_view kStateInspirationArmed =
    "Вдохновение героя (следующий бросок)";
inline constexpr std::string_view kSheetRangeHint =
    "Дальность 0 — ближний бой, досягаемость 1 клетка";
inline constexpr std::string_view kSheetEquipmentTitle = "Снаряжение";
inline constexpr std::string_view kSheetWeapons = "Оружие";
inline constexpr std::string_view kSheetArmors = "Доспех и щит";
inline constexpr std::string_view kSheetWeight = "Вес";
inline constexpr std::string_view kSheetEncumbered = "Перегружен";
inline constexpr std::string_view kSheetAcAuto = "КД (авто)";
inline constexpr std::string_view kSheetEquipped = "•";
inline constexpr std::string_view kSheetDexCap = "Ловк. до";
inline constexpr std::string_view kSheetStrengthShort = "Сил";
inline constexpr std::string_view kSheetNoDex = "без Ловкости";
inline constexpr std::string_view kSheetStealthShort = "помеха Скрытности";
inline constexpr std::string_view kSheetPoundOne = "фунт";
inline constexpr std::string_view kSheetPoundFew = "фунта";
inline constexpr std::string_view kSheetPoundMany = "фунтов";
inline constexpr std::string_view kSheetAttackShort = "атака";
inline constexpr std::string_view kSheetAmmoShort = "боеприпасы";
inline constexpr std::string_view kSheetAmmo = "Боеприпасы";
inline constexpr std::string_view kSheetNone = "нет";
inline constexpr std::string_view kSheetFinesseNote = "(Сила/Ловкость)";
inline constexpr std::string_view kSheetUnarmedDamage = "1 + мод Силы";
inline constexpr std::string_view kSheetEquipHint =
    "↑↓ — строка | Enter — взять | U — снять | Esc — закрыть";
inline constexpr std::string_view kSheetEquipViewHint =
    "Только просмотр | ↑↓ — строки | Esc — закрыть";
inline constexpr std::string_view kOneWeaponInHands =
    "В руках одно оружие: сменить профиль нечем";
inline constexpr std::string_view kSheetHint =
    "Tab — поле | PgUp/PgDn — страницы | F6 — класс | Enter — сохранить";
inline constexpr std::string_view kSheetViewHint =
    "F6 — класс | Остальные поля правит DM | Esc — закрыть";
inline constexpr std::string_view kSheetBadNumber =
    "Некорректные значения полей листа";
inline constexpr std::string_view kSheetBadHitDie =
    "Кость хитов: d6, d8, d10 или d12";
inline constexpr std::string_view kSheetBadCon =
    "Модификатор Телосложения: от -20 до 20";
inline constexpr std::string_view kSheetBadRange =
    "Дистанция атаки — целое число клеток";
inline constexpr std::string_view kSheetBadDarkvision =
    "Тёмное зрение — целое число метров (0 — нет)";
inline constexpr std::string_view kSheetBadMaxHp =
    "Максимум HP — целое число от 1";
inline constexpr std::string_view kSheetBadAutoHp =
    "Авто HP: впишите да или нет";
inline constexpr std::string_view kSheetBadHitDiceCount =
    "Число костей хитов: целое от 0 (0 — по уровню)";
inline constexpr std::string_view kSheetBadDamage =
    "Некорректное выражение урона";
inline constexpr std::string_view kSheetBadDamageType =
    "Неизвестный тип урона: дробящий, колющий, рубящий, огонь, холод, яд…";
inline constexpr std::string_view kSheetBadSkill =
    "Модификатор проверок: целое от -100 до 100";
inline constexpr std::string_view kSheetBadProficiency =
    "Владения: навыки через запятую, например «Восприятие, Скрытность»";
inline constexpr std::string_view kSheetBadAbilityScore =
    "Характеристика: целое от 1 до 30";
inline constexpr std::string_view kSheetBadAbilityMode =
    "Режим характеристик: впишите да или нет";
inline constexpr std::string_view kSheetBadSaveProficiency =
    "Владения спасбросками: Телосложение, Мудрость…";
inline constexpr std::string_view kSheetBadSpellSlots =
    "Ячейки: неверный формат — «1:4 2:3», уровень 1-9, расход не больше "
    "максимума";
inline constexpr std::string_view kSheetNoAccess =
    "Лист этого токена показывает только DM";
inline constexpr std::string_view kBestiaryTitle = "Бестиарий";
inline constexpr std::string_view kBestiaryContentPrefix = "Контент: ";
inline constexpr std::string_view kBestiaryHint =
    "1–9 — поставить | Shift+1–9 — группа | Esc — закрыть";
inline constexpr std::string_view kBestiaryScrollHint =
    "PgUp/PgDn — экран | колесо — прокрутка";
inline constexpr std::string_view kBestiaryDmOnly =
    "Бестиарий доступен только DM";

inline constexpr std::string_view kScenesTitle = "Сцены";
inline constexpr std::string_view kScenesHint =
    "1–9 — загрузить | ↑ ↓ и Enter — выбрать | Esc — закрыть";
inline constexpr std::string_view kScenesDmOnly = "Сцены переключает только DM";
inline constexpr std::string_view kScenesEditorOnly =
    "Структуру кампании меняет только редактор карт";
inline constexpr std::string_view kScenesEmpty = "Сцена не найдена";

// Состав боя: DM решает, кто в нём участвует, остальные вне порядка хода.
inline constexpr std::string_view kCombatTitle = "Состав боя";
inline constexpr std::string_view kCombatRoundPrefix = "Раунд ";
inline constexpr std::string_view kCombatJoined = ", в бою: ";
inline constexpr std::string_view kCombatHint =
    "↑ ↓ — выбор | Пробел или Enter — в бой / из боя | Esc — закрыть";
inline constexpr std::string_view kCombatNoEncounter =
    "Сначала начните бой (T)";
inline constexpr std::string_view kCombatDmOnly = "Состав боя правит только DM";
inline constexpr std::string_view kSceneNameLabel = "Новое имя: ";
inline constexpr std::string_view kSceneNameEmpty =
    "Имя сцены не может быть пустым";
inline constexpr std::string_view kSceneNameTaken = "Имя сцены уже занято";
inline constexpr std::string_view kDeleteConfirm =
    "Нажмите Del ещё раз в течение 3 секунд";
inline constexpr std::string_view kUndoDone = "Действие отменено";
inline constexpr std::string_view kUndoEmpty = "Нечего отменять";
inline constexpr std::string_view kUndoDmOnly = "Отмена доступна только DM";

inline constexpr std::string_view kMapEditorOnly =
    "Подложку карты меняет только редактор карт";
inline constexpr std::string_view kMapUsage =
    "Использование: /map карта.png | /map off | /map opacity 60 | "
    "/map scale 150";
inline constexpr std::string_view kMapMissingImage = "Нет файла подложки: ";
inline constexpr std::string_view kPortraitUsage =
    "Использование: /portrait файл.png или /portrait off";

// Подсказки для чат-команд, которые не удалось разобрать (ChatCommandError).
inline constexpr std::string_view kRollUsage =
    "Использование: /roll d20+5, 2d6+3, adv d20+5";
inline constexpr std::string_view kKickUsage = "Использование: /kick имя";
inline constexpr std::string_view kKickDmOnly = "Игроков исключает только DM";
inline constexpr std::string_view kRenameUsage = "Использование: /rename имя";
inline constexpr std::string_view kMaxHpUsage = "Использование: /maxhp 20";
inline constexpr std::string_view kDamageUsage =
    "Использование: /damage 7 или /heal 5";
inline constexpr std::string_view kAoeUsage =
    "Использование: /aoe 2d6 15 (урон и сложность спасброска)";
inline constexpr std::string_view kAoeChatDmOnly =
    "Урон по области наносит только DM";
inline constexpr std::string_view kRevealUsage =
    "Использование: /reveal или /unreveal (область под курсором), "
    "/reveal off — скрыть всё";
inline constexpr std::string_view kRevealDmOnly =
    "Области столу открывает только DM";
inline constexpr std::string_view kRevealOffMap =
    "Менять видимость можно только на клетках карты";
inline constexpr std::string_view kDeathSaveZeroHp =
    "Спасбросок от смерти нужен при 0 HP";
inline constexpr std::string_view kStabilizeDmOnly = "Стабилизирует только DM";
inline constexpr std::string_view kStabilizeZeroHp =
    "Стабилизировать можно только при 0 HP";
inline constexpr std::string_view kXpUsage =
    "Использование: /xp 300 или /xp 300 all";
inline constexpr std::string_view kXpDmOnly = "Опыт начисляет только DM";
inline constexpr std::string_view kTimeUsage =
    "Использование: /time 10 (минуты), /time 30s или /time 2h";
inline constexpr std::string_view kTimeDmOnly =
    "Время вне боя двигает только DM";
inline constexpr std::string_view kRestUsage =
    "Использование: /rest, /rest 2 (до двух костей), /longrest";
inline constexpr std::string_view kRestDmOnly = "Отдых объявляет только DM";
inline constexpr std::string_view kFallUsage =
    "Использование: /fall 30 (высота падения в футах)";
inline constexpr std::string_view kFallDmOnly = "Падение объявляет только DM";
inline constexpr std::string_view kLightUsage =
    "Использование: /light 6 (яркий, тусклый вдвое), /light 6 12, /light off";
inline constexpr std::string_view kCheckUsage =
    "Использование: /check восприятие [КС] (бросок за выбранный токен)";
inline constexpr std::string_view kCheckDmOnly =
    "Проверки способностей бросает только DM";
inline constexpr std::string_view kEquipUsage =
    "Использование: /equip длинный меч (id из файла снаряжения)";
inline constexpr std::string_view kArmorUsage =
    "Использование: /armor кольчуга (id из файла снаряжения)";
inline constexpr std::string_view kShieldUsage =
    "Использование: /shield on или /shield off";
inline constexpr std::string_view kCastUsage =
    "Использование: /cast fire_bolt [1] (id заклинания и уровень ячейки, 0 — "
    "заговор)";
inline constexpr std::string_view kInspirationUsage =
    "Использование: /inspiration или /inspiration off";
inline constexpr std::string_view kInspirationDmOnly =
    "Вдохновение героя выдаёт только DM";
// Автодополнение команд чата: короткое назначение команды в списке под полем
// ввода. Список имён и признак роли — в core/chat_suggest.
inline constexpr std::string_view kSuggestHint =
    "↑ ↓ — выбор | Enter — подставить | Esc — закрыть";
inline constexpr std::string_view kSuggestRoll = "бросок: d20+5, 2d6, adv";
inline constexpr std::string_view kSuggestClaim = "забрать персонажа";
inline constexpr std::string_view kSuggestPing = "метка «сюда»";
inline constexpr std::string_view kSuggestCast = "сотворить: id [ячейка]";
inline constexpr std::string_view kSuggestInspiration =
    "вдохновение героя: выдать или off";
inline constexpr std::string_view kSuggestLight = "свет токена: яркий, тусклый";
inline constexpr std::string_view kSuggestEquip = "надеть оружие по id";
inline constexpr std::string_view kSuggestUnequip = "снять оружие";
inline constexpr std::string_view kSuggestArmor = "надеть доспех по id";
inline constexpr std::string_view kSuggestShield = "щит: on или off";
inline constexpr std::string_view kSuggestPortrait =
    "портрет токена: файл или off";
inline constexpr std::string_view kSuggestDamage = "урон токену (с типом)";
inline constexpr std::string_view kSuggestHeal = "лечение токена";
inline constexpr std::string_view kSuggestMaxHp = "максимум HP токена";
inline constexpr std::string_view kSuggestDeathSave = "спасбросок от смерти";
inline constexpr std::string_view kSuggestMap = "подложка карты (редактор)";
inline constexpr std::string_view kSuggestKick = "исключить игрока (бан)";
inline constexpr std::string_view kSuggestScene = "сцены: список или имя";
inline constexpr std::string_view kSuggestAoe =
    "урон по области: выражение, КС";
inline constexpr std::string_view kSuggestOwner = "владелец выбранного токена";
inline constexpr std::string_view kSuggestRename = "переименовать токен";
inline constexpr std::string_view kSuggestXp = "опыт токену или всей партии";
inline constexpr std::string_view kSuggestRest = "короткий отдых по костям";
inline constexpr std::string_view kSuggestLongRest = "длинный отдых";
inline constexpr std::string_view kSuggestTime = "сдвинуть время вне боя";
inline constexpr std::string_view kSuggestFall = "урон от падения, футы";
inline constexpr std::string_view kSuggestStabilize =
    "стабилизировать при 0 HP";
inline constexpr std::string_view kSuggestReveal = "открыть область игрокам";
inline constexpr std::string_view kSuggestUnreveal = "закрыть открытую область";
inline constexpr std::string_view kSuggestCheck = "проверка навыка: навык [КС]";
inline constexpr std::string_view kSpellbookTitle = "Книга заклинаний";
inline constexpr std::string_view kSpellSlotsLabel = "Ячейки";
inline constexpr std::string_view kSpellSlotsEmpty = "нет ячеек";
inline constexpr std::string_view kSpellListLabel = "Заклинания";
inline constexpr std::string_view kSpellCastHint =
    "↑↓ выбор | 1-9 ячейка | 0 заговор | Enter — сотворить | Esc";
inline constexpr std::string_view kSpellNoTarget = "Нет цели для заклинания";
inline constexpr std::string_view kSpellNotFound =
    "Заклинание не найдено в каталоге";
inline constexpr std::string_view kSpellNoSlot = "Нет ячейки этого уровня";
inline constexpr std::string_view kSpellOutOfRange =
    "Цель вне дистанции заклинания";
inline constexpr std::string_view kSpellSelfOnly =
    "Это заклинание только на себя";
inline constexpr std::string_view kConcentrationBroken =
    "Концентрация сорвана — эффект снят";
inline constexpr std::string_view kConcentrationLabel = "Концентрация";

// Текст одного действия нижней подсказки. Какие действия показывать и в каком
// порядке, решает core/ui_hint, поэтому строки остаются здесь.
[[nodiscard]] constexpr auto HintLabel(Hint hint) -> std::string_view {
  switch (hint) {
    case Hint::kChat:
      return kHintChat;
    case Hint::kHelp:
      return kHintHelp;
    case Hint::kExitMenu:
      return kHintExitMenu;
    case Hint::kLog:
      return kHintLog;
    case Hint::kLogNewest:
      return kHintLogNewest;
    case Hint::kJournal:
      return kHintJournal;
    case Hint::kSelect:
      return kHintSelect;
    case Hint::kClaim:
      return kClaimHint;
    case Hint::kDmClaim:
      return kDmClaimHint;
    case Hint::kAttack:
      return kHintAttack;
    case Hint::kWeapon:
      return kHintWeapon;
    case Hint::kSave:
      return kHintSave;
    case Hint::kInspiration:
      return kHintInspiration;
    case Hint::kInitiative:
      return kHintInitiative;
    case Hint::kSheet:
      return kHintSheet;
    case Hint::kConditions:
      return kHintConditions;
    case Hint::kActions:
      return kHintActions;
    case Hint::kColor:
      return kColorHint;
    case Hint::kMoveRange:
      return kHintMoveRange;
    case Hint::kCrawl:
      return kHintCrawl;
    case Hint::kJump:
      return kHintJump;
    case Hint::kRuler:
      return kHintRuler;
    case Hint::kAoe:
      return kHintAoe;
    case Hint::kBestiary:
      return kHintBestiary;
    case Hint::kSpellbook:
      return kHintSpellbook;
    case Hint::kSpellbookKeys:
      return kSpellCastHint;
    case Hint::kScenes:
      return kHintScenes;
    case Hint::kDmSpawn:
      return kHintSpawn;
    case Hint::kDmAdjust:
      return kHintAdjust;
    case Hint::kDmDelete:
      return kHintDelete;
    case Hint::kDmCombat:
      return kHintCombat;
    case Hint::kDmComposition:
      return kHintComposition;
    case Hint::kDmTurn:
      return kHintTurn;
    case Hint::kDmUndo:
      return kHintUndo;
    case Hint::kAoeKeys:
      return kAoeHint;
    case Hint::kSheetKeys:
      return kSheetHint;
    case Hint::kSheetViewKeys:
      return kSheetViewHint;
    case Hint::kBestiaryKeys:
      return kBestiaryHint;
    case Hint::kScenesKeys:
      return kScenesHint;
    case Hint::kConditionsKeys:
      return kConditionsHint;
    case Hint::kConditionsViewKeys:
      return kConditionsViewHint;
    case Hint::kActionsKeys:
      return kActionsHint;
    case Hint::kCombatKeys:
      return kCombatHint;
  }
  return {};
}

}  // namespace dnd::strings
