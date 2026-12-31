// AdmissionGuide.cpp: the admission-guide mod's price guide on the park gate's ticket panel (TPW_MOD_HOOK
// admission_guide). Not the original's: the panel (src/game/ui/ui_entryPricePanel.cpp) calls it only with
// gModAdmissionGuide set (include/AdmissionGuide.h). It only reads: the park's attraction points and the balance values
// that CPerson::FeelingAboutEntryFee uses. It draws no random number, so the park goes on as it would without it.

