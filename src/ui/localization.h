#pragma once

#include "../core/settings.h"

namespace ui {

struct UiStrings {
    const wchar_t* windowTitle;
    const wchar_t* headerTitle;
    const wchar_t* headerSubtitle;

    const wchar_t* pillLanguage;
    const wchar_t* pillTopmost;
    const wchar_t* pillSound;

    const wchar_t* statusWaiting;
    const wchar_t* statusAttachedPrefix;
    const wchar_t* statusAttachedActiveSuffix;
    const wchar_t* statusAttachedReadySuffix;
    const wchar_t* statusAccessDenied;
    const wchar_t* statusAobMismatch;

    const wchar_t* featureTitle;
    const wchar_t* featureSubtitle;
    const wchar_t* toggleOn;
    const wchar_t* toggleOff;

    const wchar_t* hotkeyFallbackPrefix;
    const wchar_t* hotkeyFallbackSuffix;
    const wchar_t* hotkeyHintPrefix;
    const wchar_t* hotkeyHintSuffix;

    const wchar_t* feedbackHotkeyChangedPrefix;
    const wchar_t* feedbackLanguageChanged;
    const wchar_t* feedbackErrDetached;
    const wchar_t* feedbackErrAccessDenied;
    const wchar_t* feedbackErrAobMismatch;
    const wchar_t* feedbackRestored;
    const wchar_t* feedbackRestoreFailedPrefix;
    const wchar_t* feedbackEnabled;
    const wchar_t* feedbackEnableFailedPrefix;

    const wchar_t* footerWarning;
    const wchar_t* footerRecovery;
};

inline const UiStrings& GetStrings(roi::Language lang) {
    static constexpr UiStrings kZhStrings{
        L"墨境 (Realm of Ink) 锁血修改器",
        L"墨境 (Realm of Ink) 锁血修改器",
        L"独立单游戏版 · 适配 Realm of Ink.exe / GameAssembly.dll (x64)",

        L"中/EN",
        L"置顶",
        L"音效",

        L"等待游戏 Realm of Ink.exe / GameAssembly.dll 加载...",
        L"已连接 Realm of Ink.exe (PID: ",
        L") · 锁血已开启",
        L") · 就绪",
        L"无法打开游戏进程，请尝试以管理员身份运行",
        L"特征码未唯一匹配，已禁止修改以保护游戏进程",

        L"玩家锁血 / 生命值不减",
        L"仅锁定玩家生命值不降低，不影响敌人受击击杀与剧情推进",
        L"开",
        L"关",

        L"快捷键 ",
        L" 被占用，已自动切换底层按键轮询",
        L"快捷键: ",
        L" (点击胶囊切换 · 全屏游戏可用)",

        L"快捷键已切换为 ",
        L"界面语言已切换为 简体中文",
        L"游戏 Realm of Ink.exe 或 GameAssembly.dll 尚未就绪",
        L"无法打开游戏进程，请右键以管理员身份运行本程序",
        L"特征码未唯一匹配，已禁止修改以保护游戏进程",
        L"已关闭玩家锁血，恢复游戏原始代码",
        L"还原失败: ",
        L"已开启玩家锁血 (生命值不减)",
        L"启用失败: ",

        L"仅限单人离线游玩使用，不修改任何游戏磁盘文件",
        L"关闭开关或退出本程序将自动还原游戏原始代码",
    };

    static constexpr UiStrings kEnStrings{
        L"Realm of Ink Lock HP Trainer",
        L"Realm of Ink Lock HP Trainer",
        L"Standalone Edition · For Realm of Ink.exe / GameAssembly.dll (x64)",

        L"中/EN",
        L"On Top",
        L"Sound",

        L"Waiting for Realm of Ink.exe / GameAssembly.dll...",
        L"Attached to Realm of Ink.exe (PID: ",
        L") · Lock HP ON",
        L") · Ready",
        L"Cannot open game process. Try running as Administrator.",
        L"AOB signature mismatch. Patching disabled for safety.",

        L"Player Lock HP / Infinite Health",
        L"Locks player HP only; enemy damage, kills & story unaffected",
        L"ON",
        L"OFF",

        L"Hotkey ",
        L" in use — switched to low-level key polling",
        L"Global hotkey: ",
        L" (click pill to cycle · works in fullscreen)",

        L"Global hotkey changed to ",
        L"Language switched to English",
        L"Realm of Ink.exe or GameAssembly.dll is not ready yet.",
        L"Cannot open game process. Run this trainer as Administrator.",
        L"AOB mismatch — patching blocked to protect the game.",
        L"Player Lock HP disabled; original game code restored.",
        L"Restore failed: ",
        L"Player Lock HP enabled (HP will not decrease).",
        L"Enable failed: ",

        L"Offline single-player use only. Does not modify any game files on disk.",
        L"Turning the switch off or exiting automatically restores original game code.",
    };

    return (lang == roi::Language::EnUs) ? kEnStrings : kZhStrings;
}

}  // namespace ui
