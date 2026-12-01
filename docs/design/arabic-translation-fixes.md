# Arabic translation fixes (for batch 24, and to submit upstream to KeePassXC)

Collected from a native reader's review. Each row: current upstream Arabic → corrected.

| Source (English) | Current | Correct | Note |
|---|---|---|---|
| Clear Search | إمسح البحث | امسح البحث | imperative takes hamzat wasl, no hamza |
| Expiration | إنتهاء الصلاحية | انتهاء الصلاحية | verbal noun of a form-VIII verb takes hamzat wasl |
| Searches and Tags | البحوث و الوسوم | البحوث والوسوم | "و" attaches to the next word |
| Auto-Type (group preview label) | Auto-Type | الكتابة التلقائية | untranslated in upstream `EntryPreviewWidget` context |
| Group preview "Autotype" label (English UI) | Autotype | Auto-Type | match the spelling used everywhere else |
| Development snapshot warning banner | (untranslated, English) | needs an Arabic translation | upstream `MainWindow` string |
| Brand name in Arabic UI | Qafl | قفل | applied in batch 11 via the translation script + MainWindow title |
- "I have a key file" (unlock screen) has no Arabic translation.
