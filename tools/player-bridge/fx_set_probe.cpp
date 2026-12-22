// Temporary write/read-back probe; restores the original all-off state.
#include "effect_abi.hpp"
#include <cstdio>
#include <unistd.h>
using namespace pst::services::sound;
static void dump(const char *tag, EffectCtrlDmp *e) {
    printf("[%s] hx=%d custom=%d ai=%d mode=%d dn=%d eq10=%d sel=%d eq0=%d dc=%d dctype=%d vinyl=%d vtype=%u ca=%d direct=%d\n",
           tag, e->IsDseeHxOn()?1:0, e->IsDseeHxCustomOn()?1:0, e->IsDseeAiOn()?1:0,
           (int)e->GetDseeHxCustomMode(), e->IsDynamicNormalizerOn()?1:0,
           e->IsEq10BandOn()?1:0, e->GetSelectUsingEq(), e->GetEq10BandValue(Eq10Band::B1k),
           e->IsDcPhaseLinearizerOn()?1:0, (int)e->GetDcPhaseFilterType(),
           e->IsVinylizerOn()?1:0, e->GetVinylizerType(), e->IsClearAudioPlusOn()?1:0,
           e->IsSourceDirectOn()?1:0);
    fflush(stdout);
}
int main() {
    EffectCtrlDmp *e = new EffectCtrlDmp(); usleep(500000);
    dump("initial", e);
    e->SetDseeHx(true); usleep(300000); dump("set_dsee_hx_on", e); e->SetDseeHx(false);
    e->SetDseeHxCustom(true); usleep(300000); dump("set_custom_on", e);
    e->SetDseeHxCustomMode((DseeHxCustomMode)2); usleep(300000); dump("custom_mode_2", e);
    e->SetDseeHx(false); dump("set_dsee_hx_off_after_custom", e);
    e->SetDseeHxCustom(false);
    e->SetDseeHxCustomMode((DseeHxCustomMode)0);
    e->SetDynamicNormalizer(true); usleep(300000); dump("dn_on", e); e->SetDynamicNormalizer(false);
    e->SetSelectUsingEq(EqType::Eq10Band);
    e->SetEq10Band(true); e->SetEq10BandValue(Eq10Band::B1k, 10); usleep(300000); dump("eq10_on", e);
    e->SetEq10BandValue(Eq10Band::B1k, 0); e->SetEq10Band(false); e->SetSelectUsingEq(EqType::None);
    e->SetDcPhaseLinearizer(true); e->SetDcPhaseFilterType((DcPhaseFilterType)5); usleep(300000); dump("dc_on_type5", e);
    e->SetDcPhaseLinearizer(false); e->SetDcPhaseFilterType((DcPhaseFilterType)0);
    e->SetVinylizer(true); e->SetVinylizerType(1); usleep(300000); dump("vinyl_on_type1", e);
    e->SetVinylizer(false); e->SetVinylizerType(0);
    dump("restored", e);
    return 0;
}

