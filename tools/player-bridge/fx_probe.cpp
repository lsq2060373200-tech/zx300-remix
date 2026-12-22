// Standalone read-only probe for Sony's EffectCtrlDmp state.
#include "effect_abi.hpp"
#include <cstdio>

using namespace pst::services::sound;

int main() {
    EffectCtrlDmp *e = new EffectCtrlDmp();
    if (!e) return 1;
    printf("has_dsee_hx=%d\n", e->IsDseeHxOn() ? 1 : 0);
    printf("has_dsee_hx_custom=%d\n", e->IsDseeHxCustomOn() ? 1 : 0);
    printf("dsee_hx_mode=%d\n", (int)e->GetDseeHxCustomMode());
    printf("has_dsee_ai=%d\n", e->IsDseeAiOn() ? 1 : 0);
    printf("dn=%d\n", e->IsDynamicNormalizerOn() ? 1 : 0);
    printf("eq10=%d\n", e->IsEq10BandOn() ? 1 : 0);
    printf("eq6=%d\n", e->IsEq6BandOn() ? 1 : 0);
    printf("tone=%d\n", e->IsToneControlOn() ? 1 : 0);
    printf("eq_select=%d\n", e->GetSelectUsingEq());
    printf("dc=%d\n", e->IsDcPhaseLinearizerOn() ? 1 : 0);
    printf("dc_type=%d\n", (int)e->GetDcPhaseFilterType());
    printf("vinyl=%d\n", e->IsVinylizerOn() ? 1 : 0);
    printf("vinyl_type=%u\n", e->GetVinylizerType());
    printf("clear_audio=%d\n", e->IsClearAudioPlusOn() ? 1 : 0);
    printf("source_direct=%d\n", e->IsSourceDirectOn() ? 1 : 0);
    printf("clear_phase_hp=%d\n", e->IsClearPhaseHeadphoneOn() ? 1 : 0);
    printf("bt_fx=%d\n", e->IsBtAudioSoundEffectOn() ? 1 : 0);
    printf("eq:");
    for (int i = 0; i < 10; i++) printf(" %d", e->GetEq10BandValue((Eq10Band)i));
    printf("\n");
    fflush(stdout);
    return 0;
}
