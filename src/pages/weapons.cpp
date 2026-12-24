#include "pages/pages.h"

#include "pages/common.h"

namespace trm::pages
{
    namespace
    {
        void FillPool(const char* property)
        {
            const auto pool = game::Read<ue::UObject*>(game::Pawn(), "Character_Master_Player_C", property).value_or(nullptr);
            if (const auto most = pool ? game::Return<float>(pool, "GetValueMax") : std::nullopt)
                game::Call(pool, "ApplyDeltaReplicated", [&](game::Params& params) { return params.Set("Delta", *most); });
        }

        // Only the player's guns, so enemies don't aim better too.
        tuning::Source Profile(const char* property)
        {
            return {"RangedWeaponProfile", property, "/Items/Weapons/", true};
        }

        ue::UObject* Gun()
        {
            return game::Pawn() ? game::Return<ue::UObject*>(game::Pawn(), "GetCurrentRangedWeapon").value_or(nullptr) : nullptr;
        }
    }

    void AddWeapons()
    {
        auto& page = catalog::AddPage("Weapons", "crosshair");
        auto& tab = catalog::AddTab(page, "Guns");

        auto* ammo = catalog::Make<Toggle>("weapons.ammo.reserve", "Unlimited Ammo", "Your spare ammo never drops");
        Lock(*ammo);
        ammo->tick = [pace = Pace(250)]() mutable {
            if (pace.Due())
                for (const auto pool : {"HandGunAmmo", "LongGunAmmo", "SpecialAmmo", "HeavyWeaponAmmo"})
                    FillPool(pool);
        };

        auto* clip = catalog::Make<Toggle>("weapons.ammo.clip", "Never Reload", "The magazine stays full");
        Lock(*clip);
        clip->tick = [] {
            const auto gun = Gun();
            const auto most = gun ? game::Return<int32_t>(gun, "GetAmmoPerClip") : std::nullopt;
            const auto now = gun ? game::Return<int32_t>(gun, "GetAmmoInClip") : std::nullopt;
            if (most && now && *now < *most)
                game::Call(gun, "AddAmmoToClip", [&](game::Params& params) { return params.Set("Ammo", *most - *now); });
        };
        catalog::Add(tab, "Ammo", {ammo, clip}).Look("package", "amber");

        auto* kill = catalog::Make<Toggle>("weapons.damage.onehit", "One-Hit Kills", "Everything you do hits far harder");
        Lock(*kill);
        constexpr float Overkill = 10000000;
        kill->tick = [kill] { stats::Hold(kill, "DamageMod", Overkill); };
        kill->restore = [kill] { stats::Release(kill); };
        catalog::Add(tab, "Damage",
            {kill, StatSlider("weapons.damage.rate", "Fire Rate", "How fast your guns fire", "FireSpeedMod", 0, 200, 10),
                StatSlider("weapons.damage.reload", "Reload Speed", "How fast you reload", "ReloadSpeedMod", 0, 200, 10),
                StatSlider("weapons.damage.swing", "Melee Speed", "How fast you swing", "MeleeAttackSpeedMod", 0, 100, 5)})
            .Look("flame", "rose");

        catalog::Add(tab, "Handling",
            {ScaleSlider("weapons.handling.recoil", "Recoil", "How far shots kick your aim", 0, 200, 5,
                 {Profile("RecoilVertical"), Profile("RecoilHorizontalMin"),
                     Profile("RecoilHorizontalMax")}),
                ScaleSlider("weapons.handling.spread", "Spread", "How far shots stray", 0, 200, 5,
                    {Profile("FiringSpreadIncrement"), Profile("InitialFiringSpread"),
                        Profile("FiringSpreadMin"), Profile("FiringSpreadMax"),
                        Profile("FiringSpreadMoveMin"), Profile("FiringSpreadMoveMax"),
                        Profile("FiringSpreadAimMin"), Profile("FiringSpreadAimMax"),
                        Profile("FiringSpreadAimMoveMin"), Profile("FiringSpreadAimMoveMax"),
                        Profile("FiringSpreadAimScopeMin"), Profile("FiringSpreadAimScopeMax")}),
                ScaleSlider("weapons.handling.sway", "Sway", "How much your aim drifts", 0, 200, 5,
                    {Profile("SwayScalar"), Profile("SwayScalarAim"),
                        Profile("SwayScalarScope")})})
            .Look("crosshair", "blue");
    }
}
