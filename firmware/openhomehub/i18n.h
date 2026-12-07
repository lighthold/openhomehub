#pragma once
// Every user-facing string the firmware shows (screen and setup page). Speech comes from the relay, not from here.
// Screen strings may use printable ASCII, Latin-1 (umlauts, the degree sign) and typographic dashes and quotes: that
// is what the UI fonts hold (tools/make_ui_fonts.sh); other characters show as a box.
#include "config.h"

#if UI_LANG_DE
#define TXT_LISTENING   "JETZT SPRECHEN"
#define TXT_UPDATING    "AKTUALISIERE"
#define TXT_PORTAL_FMT  "WLAN verbinden:\n%s\nPasswort: %s"        // hotspot name, hotspot password
#define TXT_MATTER_TITLE "Matter"                                    // pairing card (ui_matter_card); a tap closes it
#define TXT_MATTER_HINT  "In der Home-App scannen"
#define TXT_ALLOW        "Erlauben"                                  // approval card (ui_approval): the agent asks
#define TXT_DENY         "Ablehnen"
#define TXT_APPROVE_TITLE "Darf ich?"
#define TXT_APPROVE_VOICE "Sag ja oder nein"                         // boards without buttons (the minis)
#define TXT_APPROVE_TOUCH "Nur per Tippen"                           // shell, edits, deletes: a tap, never a spoken yes
#define TXT_REC          "REC"                                       // meeting recording mark (ui_meeting)
#define TXT_REC_STOP     "Tippen: Ende"
#define TXT_NOTICES_END  "Keine weiteren"
#define TXT_FACE_TIMER   "TIMER"                                     // swipe screens (faces.cpp)
#define TXT_FACE_TALK    "Sprechminuten übrig"
#define TXT_RING_ALARM   "AUFWACHEN"
#define TXT_RING_TIMER   "ZEIT UM"
#define TXT_RING_STOP    "Tippen zum Beenden"
static const char* const TXT_WDAY[7]  = { "So", "Mo", "Di", "Mi", "Do", "Fr", "Sa" };
static const char* const TXT_MONTH[12] = { "Jan", "Feb", "Mrz", "Apr", "Mai", "Jun", "Jul", "Aug", "Sep", "Okt", "Nov", "Dez" };
#define TXT_DATE_DAY_FIRST 1                                          // "Sa 6. Dez"
// The relay's weather words (relay/src/logic.ts wxText, English on the wire) as shown on the clock card.
static const char* const TXT_WX[][2] = { { "Clear", "Klar" }, { "Partly cloudy", "Heiter" }, { "Cloudy", "Bedeckt" },
  { "Fog", "Nebel" }, { "Drizzle", "Niesel" }, { "Rain", "Regen" }, { "Snow", "Schnee" }, { "Storms", "Gewitter" } };
// Setup page (UTF-8 is fine here: the phone's browser renders it)
#define TXT_WEB_TITLE   "%NAME% einrichten"
#define TXT_WEB_SSID    "WLAN-Name (auswählen oder eintippen)"
#define TXT_WEB_PASS    "WLAN-Passwort"
#define TXT_WEB_SHOW    "Passwort anzeigen"
#define TXT_WEB_BUTTON  "Verbinden"
#define TXT_WEB_TIP     "Tipp: %NAME% dreimal kurz aus- und wieder einstecken, um hierher zurückzukommen."
#define TXT_WEB_NOREACH "Ich erreiche „%SSID%“ nicht. Wähle unten dein WLAN."
#define TXT_WEB_SAVED   "Gespeichert. Starte neu …"
#define TXT_WEB_BAD     "WLAN-Name 1–32 Zeichen, Passwort leer, 8–63 Zeichen oder 64 Hex-Ziffern. Bitte zurück und nochmal."
#else
#define TXT_LISTENING   "LISTENING"
#define TXT_UPDATING    "UPDATING"
#define TXT_PORTAL_FMT  "Join Wi-Fi\n%s\npassword %s"
#define TXT_MATTER_TITLE "Matter"
#define TXT_MATTER_HINT  "Scan in your home app"
#define TXT_ALLOW        "Allow"
#define TXT_DENY         "Deny"
#define TXT_APPROVE_TITLE "May I?"
#define TXT_APPROVE_VOICE "Say yes or no"
#define TXT_APPROVE_TOUCH "Tap only"
#define TXT_REC          "REC"
#define TXT_REC_STOP     "Tap to stop"
#define TXT_NOTICES_END  "No more"
#define TXT_FACE_TIMER   "TIMER"
#define TXT_FACE_TALK    "talk minutes left"
#define TXT_RING_ALARM   "WAKE UP"
#define TXT_RING_TIMER   "TIME UP"
#define TXT_RING_STOP    "Tap to stop"
static const char* const TXT_WDAY[7]  = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
static const char* const TXT_MONTH[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
#define TXT_DATE_DAY_FIRST 0                                          // "Sat Dec 6"
static const char* const TXT_WX[][2] = { { "", "" } };                  // shown as sent
#define TXT_WEB_TITLE   "Set up %NAME%"
#define TXT_WEB_SSID    "Wi-Fi name (pick or type)"
#define TXT_WEB_PASS    "Wi-Fi password"
#define TXT_WEB_SHOW    "show password"
#define TXT_WEB_BUTTON  "Connect"
#define TXT_WEB_TIP     "Tip: unplug and plug %NAME% in 3 times to come back here."
#define TXT_WEB_NOREACH "I can't reach \"%SSID%\". Pick your Wi-Fi below."
#define TXT_WEB_SAVED   "Saved. Restarting..."
#define TXT_WEB_BAD     "Wi-Fi name 1-32 characters, password empty, 8-63 characters or 64 hex digits. Please go back and try again."
#endif
