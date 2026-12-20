#if defined __core_currency_included
    #endinput
#endif
#define __core_currency_included

#pragma semicolon 1

#include <amxmodx>
#include "MWallet/Utils"
#include "MWallet/Forwards"
#include "MWallet/ArrayMap"
#include "MWallet/Events"

enum _:S_Currency {
    Currency_Name[MWALLET_CURRENCY_MAX_NAME_LEN],
    Currency_FormatRule[MWALLET_CURRENCY_MAX_FORMAT_LEN],
    T_Events:Currency_Events,
    bool:Currency_RoundingEnabled,
    Currency_RoundingPrecision,
    floatround_method:Currency_RoundingMethod,
    Float:Currency_RoundingScale,
}

// Как-то добавить названия валют для отображения

static ArrayMap(gCurrencies);
static Trie:g_tFormatOverrides = Invalid_Trie;

#define Currency__Call(%1,%2,[%3]) CompositeMacros( \
    Events_SetReturnedValue(0); \
    Events_CallP(%1[Currency_Events], %2, [%3]); \
)

#define Currency__CallOrDefault(%1,%2,[%3]) \
    if (Events_HasListeners(%1[Currency_Events], %2)) { \
        Currency__Call(%1, %2, [%3]); \
    } else 

#define Currency__CallOrError(%1,%2,[%3]) CompositeMacros( \
    Currency__CallOrDefault(%1, %2, [%3]) { \
        log_error(0, "Currency `%s` must implements GET and SET methods.", %1[Currency_Name]); \
    } \
)

bool:Currency_IsInited() {
    return ArrayMapCreated(gCurrencies);
}

Currency_Init() {
    if (!Currency_IsInited()) {
        InitArrayMap(gCurrencies, S_Currency, 4);
    }
}

Currency_GetById(const T_Currency:iCurrency, Currency[S_Currency]) {
    ArrayMapGetiArray(gCurrencies, iCurrency, Currency);
}

stock Float:Currency_NormalizeAmount(const Currency[S_Currency], const Float:fAmount) {
    if (!Currency[Currency_RoundingEnabled]) {
        return fAmount;
    }

    if (Currency[Currency_RoundingPrecision] == 0) {
        return float(floatround(fAmount, Currency[Currency_RoundingMethod]));
    }

    new Float:fScale = Currency[Currency_RoundingScale];
    new Float:fScaled = floatmul(fAmount, fScale);

    // Avoid losing a precision tick when the value is already rounded
    // but its float representation is slightly below/above the integer.
    new Float:fNearest = float(floatround(fScaled, floatround_round));
    new Float:fDifference = floatabs(floatsub(fScaled, fNearest));
    new Float:fTolerance = floatmul(floatabs(fScaled), 0.0000002);
    if (fTolerance < 0.0000002) {
        fTolerance = 0.0000002;
    }

    if (fDifference <= fTolerance) {
        return floatdiv(fNearest, fScale);
    }

    return floatdiv(
        float(floatround(fScaled, Currency[Currency_RoundingMethod])),
        fScale
    );
}

stock bool:Currency_SetRounding(
    const T_Currency:iCurrency,
    const iPrecision,
    const floatround_method:iMethod
) {
    if (iPrecision < 0 || iPrecision > MWALLET_CURRENCY_MAX_ROUND_PRECISION) {
        log_error(0, "Invalid rounding precision (%d). Must be between 0 and %d.", iPrecision, MWALLET_CURRENCY_MAX_ROUND_PRECISION);
        return false;
    }

    if (_:iMethod < _:floatround_round || _:iMethod > _:floatround_tozero) {
        log_error(0, "Invalid rounding method (%d).", _:iMethod);
        return false;
    }

    new Currency[S_Currency];
    Currency_GetById(iCurrency, Currency);

    Currency[Currency_RoundingEnabled] = true;
    Currency[Currency_RoundingPrecision] = iPrecision;
    Currency[Currency_RoundingMethod] = iMethod;

    new Float:fScale = 1.0;
    for (new i = 0; i < iPrecision; ++i) {
        fScale = floatmul(fScale, 10.0);
    }
    Currency[Currency_RoundingScale] = fScale;

    ArrayMapSetiArray(gCurrencies, iCurrency, Currency);
    return true;
}

Currency_Count() {
    return ArrayMapSize(gCurrencies);
}

T_Currency:Currency_Create(const sName[], const sFormat[] = "") {
    new Currency[S_Currency];
    
    copy(Currency[Currency_Name], charsmax(Currency[Currency_Name]), sName);
    copy(Currency[Currency_FormatRule], charsmax(Currency[Currency_FormatRule]), sFormat[0] ? sFormat : MWALLET_CURRENCY_DEFAULT_FORMAT);
    Currency[Currency_Events] = Events_Init(E_CurrencyEvents);
    Currency[Currency_RoundingEnabled] = false;
    Currency[Currency_RoundingPrecision] = 0;
    Currency[Currency_RoundingMethod] = floatround_round;
    Currency[Currency_RoundingScale] = 1.0;

    new T_Currency:iCurrency = T_Currency:ArrayMapPushArray(gCurrencies, Currency, Currency[Currency_Name]);
    Forwards_CallP("CurrencyCreated", iCurrency);
    
    Dbg_Log("Currency_Create('%s', ?) return %d", sName, iCurrency);
    return iCurrency;
}

T_Currency:Currency_Find(const sName[]) {
    return T_Currency:ArrayMapGetIndex(gCurrencies, sName);
}

T_Currency:Currency_FindOrError(const sName[]) {
    new T_Currency:iCurrency = Currency_Find(sName);
    if (iCurrency == Invalid_Currency) {
        log_error(0, "Currency '%s' not found.", sName);
    }
    return iCurrency;
}

bool:Currency_AddListener(
    const T_Currency:iCurrency,
    const E_CurrencyEvents:iEvent,
    const iPlugin,
    const sCallback[]
) {
    new Currency[S_Currency];
    Currency_GetById(iCurrency, Currency);

    new iListener = -1;
    switch (iEvent) {
        case Currency_OnSet, Currency_OnIsEnough, Currency_OnCredit, Currency_OnDebit:
            // (const UserId, const iAmount)
            iListener = CreateOneForward(iPlugin, sCallback, FP_CELL, FP_CELL);

        case Currency_OnGet:
            // (const UserId)
            iListener = CreateOneForward(iPlugin, sCallback, FP_CELL);
    }

    if (iListener < 0) {
        log_error(0, "Can`t create forward for function '%s' in plugin #%d.", sCallback, iPlugin);
        return false;
    }

    Events_PushListener(Currency[Currency_Events], iEvent, iListener);
    return true;
}

Currency_Format(const T_Currency:iCurrency, const Float:fAmount, sOut[], const iOutLen) {
    static Currency[S_Currency];
    Currency_GetById(iCurrency, Currency);

    new Float:fRoundedAmount = Currency_NormalizeAmount(Currency, fAmount);

    static sFormatOverride[MWALLET_CURRENCY_MAX_FORMAT_LEN];
    if (
        g_tFormatOverrides != Invalid_Trie
        && TrieGetString(g_tFormatOverrides, Currency[Currency_Name], sFormatOverride, charsmax(sFormatOverride))
    ) {
        return formatex(sOut, iOutLen, sFormatOverride, fRoundedAmount);
    }
    
    return formatex(sOut, iOutLen, Currency[Currency_FormatRule], fRoundedAmount);
}

Currency_PutFormatOverride(const sCurrencyName[], const sFormat[]) {
    if (g_tFormatOverrides == Invalid_Trie) {
        g_tFormatOverrides = TrieCreate();
    }

    return TrieSetString(g_tFormatOverrides, sCurrencyName, sFormat);
}

Float:Currency_OpGet(const T_Currency:iCurrency, const UserId) {
    new Currency[S_Currency];
    Currency_GetById(iCurrency, Currency);

    Currency__CallOrError(Currency, Currency_OnGet, [UserId]);

    new Float:fAmount = Float:Events_GetReturnedValue();
    return Currency_NormalizeAmount(Currency, fAmount);
}

bool:Currency_OpSet(const T_Currency:iCurrency, const UserId, const Float:fAmount) {
    new Currency[S_Currency];
    Currency_GetById(iCurrency, Currency);

    new Float:fRoundedAmount = Currency_NormalizeAmount(Currency, fAmount);
    Currency__CallOrError(Currency, Currency_OnSet, [UserId, fRoundedAmount]);

    return Events_GetReturnedValue();
}

bool:Currency_OpIsEnough(const T_Currency:iCurrency, const UserId, const Float:fAmount) {
    new Currency[S_Currency];
    Currency_GetById(iCurrency, Currency);

    new Float:fRoundedAmount = Currency_NormalizeAmount(Currency, fAmount);

    Currency__CallOrDefault(Currency, Currency_OnIsEnough, [UserId, fRoundedAmount]) {
        return Currency_OpGet(iCurrency, UserId) >= fRoundedAmount;
    }

    return Events_GetReturnedValue();
}

bool:Currency_OpCredit(const T_Currency:iCurrency, const UserId, const Float:fAmount) {
    new Currency[S_Currency]; 
    Currency_GetById(iCurrency, Currency);

    new Float:fRoundedAmount = Currency_NormalizeAmount(Currency, fAmount);

    Currency__CallOrDefault(Currency, Currency_OnCredit, [UserId, fRoundedAmount]) {
        if (!Currency_OpIsEnough(iCurrency, UserId, fRoundedAmount)) {
            return false;
        } else {
            return Currency_OpSet(iCurrency, UserId, Currency_OpGet(iCurrency, UserId) - fRoundedAmount);
        }
    }

    return Events_GetReturnedValue();
}

bool:Currency_OpDebit(const T_Currency:iCurrency, const UserId, const Float:fAmount) {
    new Currency[S_Currency];
    Currency_GetById(iCurrency, Currency);

    new Float:fRoundedAmount = Currency_NormalizeAmount(Currency, fAmount);

    Currency__CallOrDefault(Currency, Currency_OnDebit, [UserId, fRoundedAmount]) {
        return Currency_OpSet(iCurrency, UserId, Currency_OpGet(iCurrency, UserId) + fRoundedAmount);
    }

    return Events_GetReturnedValue();
}
