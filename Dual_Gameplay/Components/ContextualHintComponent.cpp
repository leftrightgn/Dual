#include "pch.h"
#include "ContextualHintComponent.h"
#include "Common/GameplayMessages.h"
#include "../../External/Engine/Camera/CameraController.h"
#include "../../External/Engine/Common/StringUtils.h"
#include "../../External/Engine/Components/UIComponent.h"
#include "../../External/Engine/Framework/Game.h"
#include "../../External/Engine/Message/Messenger.h"
#if HEIN_WITH_EDITOR
#include "../../External/Engine/ImGui/imgui.h"
#endif
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace HEIN
{
	static Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> s_hintFeatherTex;
	static Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> s_hintDiamondTex;
	static Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> s_eldenDotGlowTex;
	static Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> s_eldenDotCoreTex;
	static bool s_hintCleanupRegistered = false;

	static void EnsureHintTextureCleanup()
	{
		if (!s_hintCleanupRegistered)
		{
			s_hintCleanupRegistered = true;
			Game::RegisterDeviceCleanupCallback([]()
			{
				s_hintFeatherTex.Reset();
				s_hintDiamondTex.Reset();
				s_eldenDotGlowTex.Reset();
				s_eldenDotCoreTex.Reset();
			});
		}
	}

	// Build a soft horizontal gradient strip (0 alpha at edges, smooth peak in center) so prompts have no hard boxy border.
	static ID3D11ShaderResourceView* GetOrCreateFeatherStripTexture(ID3D11Device* device)
	{
		if (!device) return nullptr;
		EnsureHintTextureCleanup();
		if (s_hintFeatherTex) return s_hintFeatherTex.Get();

		constexpr int kW = 64;
		uint32_t pixels[kW] = {};
		for (int x = 0; x < kW; ++x)
		{
			const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(kW);
			const float distCenter = std::abs(u - 0.5f) * 2.0f;
			const float fade = std::clamp(1.0f - distCenter * distCenter, 0.0f, 1.0f);
			const float smooth = fade * fade * (3.0f - 2.0f * fade);
			const uint8_t alphaByte = static_cast<uint8_t>(std::clamp(smooth * 255.0f, 0.0f, 255.0f));
			pixels[x] = (static_cast<uint32_t>(alphaByte) << 24) | 0x00FFFFFFu;
		}

		D3D11_TEXTURE2D_DESC desc = {};
		desc.Width = kW;
		desc.Height = 1;
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_IMMUTABLE;
		desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

		D3D11_SUBRESOURCE_DATA initData = {};
		initData.pSysMem = pixels;
		initData.SysMemPitch = kW * sizeof(uint32_t);

		Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
		if (FAILED(device->CreateTexture2D(&desc, &initData, tex.GetAddressOf()))) return nullptr;
		if (FAILED(device->CreateShaderResourceView(tex.Get(), nullptr, s_hintFeatherTex.GetAddressOf()))) return nullptr;
		return s_hintFeatherTex.Get();
	}

	// Crisp 4-point Elden-style diamond crest matching the top-center Soulslike header divider.
	static ID3D11ShaderResourceView* GetOrCreateHintDiamondTexture(ID3D11Device* device)
	{
		if (!device) return nullptr;
		EnsureHintTextureCleanup();
		if (s_hintDiamondTex) return s_hintDiamondTex.Get();

		constexpr int kS = 24;
		uint32_t pixels[kS * kS] = {};
		for (int y = 0; y < kS; ++y)
		{
			const float v = ((static_cast<float>(y) + 0.5f) / static_cast<float>(kS)) * 2.0f - 1.0f;
			for (int x = 0; x < kS; ++x)
			{
				const float u = ((static_cast<float>(x) + 0.5f) / static_cast<float>(kS)) * 2.0f - 1.0f;
				const float manhattan = std::abs(u) + std::abs(v);
				const float alpha = std::clamp((0.88f - manhattan) / 0.20f, 0.0f, 1.0f);
				const uint8_t a = static_cast<uint8_t>(alpha * 255.0f);
				pixels[y * kS + x] = (static_cast<uint32_t>(a) << 24) | 0x00FFFFFFu;
			}
		}

		D3D11_TEXTURE2D_DESC desc = {};
		desc.Width = kS;
		desc.Height = kS;
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_IMMUTABLE;
		desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

		D3D11_SUBRESOURCE_DATA initData = {};
		initData.pSysMem = pixels;
		initData.SysMemPitch = kS * sizeof(uint32_t);

		Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
		if (FAILED(device->CreateTexture2D(&desc, &initData, tex.GetAddressOf()))) return nullptr;
		if (FAILED(device->CreateShaderResourceView(tex.Get(), nullptr, s_hintDiamondTex.GetAddressOf()))) return nullptr;
		return s_hintDiamondTex.Get();
	}

	// Build a soft exponential radial corona with a subtle 4-point gleam (tinted blue for vessels, red for enemies).
	static ID3D11ShaderResourceView* GetOrCreateEldenDotGlowTexture(ID3D11Device* device)
	{
		if (!device) return nullptr;
		EnsureHintTextureCleanup();
		if (s_eldenDotGlowTex) return s_eldenDotGlowTex.Get();

		constexpr int kS = 64;
		uint32_t pixels[kS * kS] = {};
		for (int y = 0; y < kS; ++y)
		{
			const float v = ((static_cast<float>(y) + 0.5f) / static_cast<float>(kS)) * 2.0f - 1.0f;
			for (int x = 0; x < kS; ++x)
			{
				const float u = ((static_cast<float>(x) + 0.5f) / static_cast<float>(kS)) * 2.0f - 1.0f;
				const float r = std::sqrt(u * u + v * v);

				// Smooth Elden Ring-style luminous corona fading cleanly to zero at the edge.
				const float edgeFade = std::clamp(1.0f - r, 0.0f, 1.0f);
				const float radialGlow = std::exp(-r * 4.2f) * edgeFade;
				const float starH = std::exp(-std::abs(v) * 18.0f) * std::exp(-std::abs(u) * 3.8f) * edgeFade;
				const float starV = std::exp(-std::abs(u) * 18.0f) * std::exp(-std::abs(v) * 3.8f) * edgeFade;
				const float alpha = std::clamp(radialGlow * 1.15f + (starH + starV) * 0.28f, 0.0f, 1.0f);

				const uint8_t ab = static_cast<uint8_t>(alpha * 255.0f);
				pixels[y * kS + x] = (static_cast<uint32_t>(ab) << 24) | 0x00FFFFFFu;
			}
		}

		D3D11_TEXTURE2D_DESC desc = {};
		desc.Width = kS;
		desc.Height = kS;
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_IMMUTABLE;
		desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

		D3D11_SUBRESOURCE_DATA initData = {};
		initData.pSysMem = pixels;
		initData.SysMemPitch = kS * sizeof(uint32_t);

		Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
		if (FAILED(device->CreateTexture2D(&desc, &initData, tex.GetAddressOf()))) return nullptr;
		if (FAILED(device->CreateShaderResourceView(tex.Get(), nullptr, s_eldenDotGlowTex.GetAddressOf()))) return nullptr;
		return s_eldenDotGlowTex.Get();
	}

	// Build the razor-sharp pure-white center pinhole drawn over the colored corona.
	static ID3D11ShaderResourceView* GetOrCreateEldenDotCoreTexture(ID3D11Device* device)
	{
		if (!device) return nullptr;
		EnsureHintTextureCleanup();
		if (s_eldenDotCoreTex) return s_eldenDotCoreTex.Get();

		constexpr int kS = 64;
		uint32_t pixels[kS * kS] = {};
		for (int y = 0; y < kS; ++y)
		{
			const float v = ((static_cast<float>(y) + 0.5f) / static_cast<float>(kS)) * 2.0f - 1.0f;
			for (int x = 0; x < kS; ++x)
			{
				const float u = ((static_cast<float>(x) + 0.5f) / static_cast<float>(kS)) * 2.0f - 1.0f;
				const float r = std::sqrt(u * u + v * v);
				const float core = std::clamp((0.20f - r) / 0.07f, 0.0f, 1.0f);
				const uint8_t ab = static_cast<uint8_t>(core * 255.0f);
				pixels[y * kS + x] = (static_cast<uint32_t>(ab) << 24) | 0x00FFFFFFu;
			}
		}

		D3D11_TEXTURE2D_DESC desc = {};
		desc.Width = kS;
		desc.Height = kS;
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_IMMUTABLE;
		desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

		D3D11_SUBRESOURCE_DATA initData = {};
		initData.pSysMem = pixels;
		initData.SysMemPitch = kS * sizeof(uint32_t);

		Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
		if (FAILED(device->CreateTexture2D(&desc, &initData, tex.GetAddressOf()))) return nullptr;
		if (FAILED(device->CreateShaderResourceView(tex.Get(), nullptr, s_eldenDotCoreTex.GetAddressOf()))) return nullptr;
		return s_eldenDotCoreTex.Get();
	}

	ContextualHintComponent::ContextualHintComponent(Actor* owner)
		: IComponent(owner)
	{
	}

	ContextualHintComponent::~ContextualHintComponent()
	{
		if (Messenger* msg = Messenger::GetInstance())
		{
			msg->UnRegisterObserver(this);
		}
	}

	void ContextualHintComponent::ApplyDefaultDualHintRules()
	{
		m_rules.clear();
		auto addRule = [&](const char* id, HintTriggerKind kind, const char* glyph, const char* text, float delay, float minDur, Message::MessageID completeMsg)
		{
			HintRule r;
			r.id = id;
			r.triggerKind = kind;
			r.keyGlyph = glyph;
			r.message = text;
			r.hesitationDelay = delay;
			r.minDisplayDuration = minDur;
			r.completionMessageID = completeMsg;
			r.enabled = true;
			r.completed = false;
			m_rules.push_back(std::move(r));
		};

		// Minimal 1-2 word progression: Ghost -> Greystone movement -> Mage spells -> Minion/Boss combat.
		// Priority order lets urgent/context beats (Stamina lock, Combat, Mage) take over naturally without blocking freedom.
		addRule("hint_stamina_swap", HintTriggerKind::StaminaLocked, "Hold Q", "Soul Sling", 0.0f, 1.6f, 0);
		addRule("hint_strategic_space", HintTriggerKind::VesselsTooCloseOnSling, "Hold Q", "Spread Vessels", 0.0f, 2.4f, 0);
		addRule("hint_move", HintTriggerKind::MoveBasic, "WASD", "Move", 0.6f, 0.4f, 0);
		addRule("hint_combat_lockon", HintTriggerKind::InCombatNoLockOn, "Tab", "Lock On", 0.8f, 0.5f, 0);
		addRule("hint_combat_attack", HintTriggerKind::CombatAttack, "LMB", "Attack", 0.4f, 0.5f, 0);
		addRule("hint_combat_block", HintTriggerKind::CombatBlock, "RMB", "Block / Parry", 0.5f, 0.5f, GameplayMessage::COMBAT_ACTION_BLOCK);
		addRule("hint_combat_sling", HintTriggerKind::CombatSoulSling, "Hold Q", "Soul Sling", 1.2f, 0.8f, 0);
		addRule("hint_mage_cast", HintTriggerKind::MageCastSpell, "LMB", "Cast Spell", 0.4f, 0.5f, 0);
		addRule("hint_mage_switch", HintTriggerKind::HasSpellChannel, "C / 1-4", "Change Spell", 0.4f, 0.5f, GameplayMessage::COMBAT_SLOT_CYCLE_UP);
		addRule("hint_sprint", HintTriggerKind::SprintBasic, "Shift + WASD", "Sprint", 0.5f, 0.4f, 0);
		addRule("hint_jump", HintTriggerKind::JumpBasic, "F", "Jump", 0.5f, 0.4f, GameplayMessage::COMBAT_ACTION_JUMP);
		addRule("hint_dodge", HintTriggerKind::DodgeBasic, "Space", "Dodge Roll", 0.5f, 0.4f, GameplayMessage::COMBAT_ACTION_DODGE);

		m_ruleTimers.assign(m_rules.size(), 0.0f);
		m_activeRuleIndex = -1;
		m_activeDisplayTimer = 0.0f;
		m_displayAlpha = 0.0f;
		m_calloutTitle.clear();
		m_calloutDetail.clear();
		m_calloutTimer = 0.0f;
		m_calloutAlpha = 0.0f;
	}

	void ContextualHintComponent::ApplyDefaultDiscoveryCallouts()
	{
		m_calloutRules.clear();
		const DirectX::SimpleMath::Vector4 gold(0.98f, 0.84f, 0.42f, 1.0f);
		const DirectX::SimpleMath::Vector4 iceBlue(0.45f, 0.86f, 1.0f, 1.0f);
		const DirectX::SimpleMath::Vector4 amber(0.96f, 0.64f, 0.30f, 1.0f);
		const DirectX::SimpleMath::Vector4 crimson(0.98f, 0.28f, 0.26f, 1.0f);

		auto addCallout = [&](const char* id, Message::MessageID msgID, const char* title, const char* detail, const DirectX::SimpleMath::Vector4& color, float duration)
		{
			DiscoveryCalloutRule rule;
			rule.id = id;
			rule.messageID = msgID;
			rule.title = title;
			rule.detail = detail;
			rule.accentColor = color;
			rule.duration = duration;
			rule.enabled = true;
			m_calloutRules.push_back(std::move(rule));
		};

		addCallout("perfect_parry", GameplayMessage::COMBAT_PERFECT_PARRY, "P E R F E C T   P A R R Y", "Soul Sling cooldown reset", gold, 2.5f);
		addCallout("parry_lockout", GameplayMessage::COMBAT_PARTIAL_PARRY_LOCKOUT, "P A R R Y   L O C K O U T", "Time [RMB] on impact - avoid mashing", amber, 2.6f);
		addCallout("partial_parry", GameplayMessage::COMBAT_PARTIAL_PARRY, "P A R T I A L   P A R R Y", "Deflect closer to impact for a full parry", amber, 2.3f);
		addCallout("guard_broken", GameplayMessage::COMBAT_GUARD_BREAK, "G U A R D   B R O K E N", "Watch stamina or dodge heavy strikes", crimson, 2.6f);
		addCallout("guard_counter", GameplayMessage::COMBAT_GUARD_COUNTER, "G U A R D   C O U N T E R", "Enemy poise shattered", gold, 2.2f);
		addCallout("stamina_depleted", GameplayMessage::COMBAT_STAMINA_EXHAUSTED, "S T A M I N A   D E P L E T E D", "Hold [Q] to Soul Sling and refill", amber, 2.6f);
		addCallout("near_miss_surge", GameplayMessage::COMBAT_SOUL_SLING_NEAR_MISS, "N E A R - M I S S   S U R G E", "Risky flight bonus (1.6x damage)", iceBlue, 2.6f);
		addCallout("linger_bait", GameplayMessage::COMBAT_SOUL_SLING_LINGER_BAIT, "L I N G E R I N G   B A I T", "Previous vessel finishes attack and holds aggro", iceBlue, 2.6f);
		addCallout("soul_surge", GameplayMessage::COMBAT_SOUL_SLING_SURGE, "S O U L   S U R G E", "Stamina and mana refilled (1.3x damage)", iceBlue, 2.2f);
		addCallout("soul_intercepted", GameplayMessage::COMBAT_SOUL_SLING_INTERCEPT, "S O U L   I N T E R C E P T E D", "Avoid swapping across the red tether", crimson, 2.8f);
	}

	void ContextualHintComponent::ResetProgress()
	{
		for (auto& r : m_rules)
		{
			r.completed = false;
		}
		m_ruleTimers.assign(m_rules.size(), 0.0f);
		m_unblockedHitStreak = 0;
		m_needsSpacingHint = false;
		m_hasCompletedFirstPossess = false;
		m_isMovingObserved = false;
		m_dotAlpha = 0.0f;
		m_enemyDotAlpha = 0.0f;
		m_activeRuleIndex = -1;
		m_activeDisplayTimer = 0.0f;
		m_displayAlpha = 0.0f;
		m_calloutTitle.clear();
		m_calloutDetail.clear();
		m_calloutTimer = 0.0f;
		m_calloutAlpha = 0.0f;
	}

	void ContextualHintComponent::TriggerDiscoveryCallout(
		const std::string& title,
		const std::string& detail,
		const DirectX::SimpleMath::Vector4& accent,
		float duration
	)
	{
		if (!m_enableDiscoveryCallouts || title.empty()) return;
		m_calloutTitle = title;
		m_calloutDetail = detail;
		m_calloutAccent = accent;
		m_calloutDuration = std::max(0.6f, duration);
		m_calloutTimer = m_calloutDuration;
	}

	void ContextualHintComponent::Start()
	{
		m_ruleTimers.assign(m_rules.size(), 0.0f);
		m_activeRuleIndex = -1;
		m_activeDisplayTimer = 0.0f;
		m_displayAlpha = 0.0f;
		m_dotAlpha = 0.0f;
		m_enemyDotAlpha = 0.0f;
	}

	void ContextualHintComponent::SyncMessengerRegistration(ActorID targetActorID)
	{
		if (targetActorID == m_registeredActorID) return;
		if (Messenger* msg = Messenger::GetInstance())
		{
			if (m_registeredActorID != INVALID_ACTOR_ID)
			{
				msg->UnRegisterObserver(this);
			}
			if (targetActorID != INVALID_ACTOR_ID)
			{
				msg->Register(targetActorID, this);
			}
		}
		m_registeredActorID = targetActorID;
	}

	void ContextualHintComponent::MarkRulesByTrigger(HintTriggerKind kind)
	{
		for (auto& r : m_rules)
		{
			if (r.triggerKind == kind)
			{
				r.completed = true;
			}
		}
	}

	void ContextualHintComponent::UpdateObservation(const HintObservationContext& ctx)
	{
		SyncMessengerRegistration(ctx.observedActorID);

		if (ctx.isGameplayActive && ctx.observedActorID != INVALID_ACTOR_ID && ctx.observedActorID == m_prevObservedActorID)
		{
			if (ctx.activeHealthRatio < m_prevHealthRatio - 0.01f)
			{
				++m_unblockedHitStreak;
			}
		}
		else
		{
			m_unblockedHitStreak = 0;
		}

		if (ctx.hasNearbyPossessTarget)
		{
			m_dotWorldPos = ctx.nearbyPossessWorldPos;
		}
		if (ctx.hasLockedTarget)
		{
			m_enemyDotWorldPos = ctx.lockedTargetWorldPos;
		}
		if (ctx.justPossessedOrAttuned || (m_prevWasGhost && !ctx.isGhost))
		{
			m_hasCompletedFirstPossess = true;
			MarkRulesByTrigger(HintTriggerKind::GhostPossess);
		}
		if (ctx.isLockedOn)
		{
			MarkRulesByTrigger(HintTriggerKind::InCombatNoLockOn);
		}
		if (ctx.justCompletedSling)
		{
			m_hasCompletedFirstPossess = true;
			MarkRulesByTrigger(HintTriggerKind::HasMultipleVessels);
			MarkRulesByTrigger(HintTriggerKind::StaminaLocked);
			MarkRulesByTrigger(HintTriggerKind::CombatSoulSling);
			if (ctx.lastSlingDistance < m_minStrategicSpacing)
			{
				m_needsSpacingHint = true;
			}
			else
			{
				m_needsSpacingHint = false;
				MarkRulesByTrigger(HintTriggerKind::VesselsTooCloseOnSling);
			}
		}

		m_prevObservedActorID = ctx.observedActorID;
		m_prevHealthRatio = ctx.activeHealthRatio;
		m_prevWasGhost = ctx.isGhost;
		m_obs = ctx;
	}

	void ContextualHintComponent::OnMessageAccepted(Message::MessageID messageID)
	{
		if (messageID == GameplayMessage::COMBAT_MOVE_FORWARD ||
			messageID == GameplayMessage::COMBAT_MOVE_BACKWARD ||
			messageID == GameplayMessage::COMBAT_MOVE_LEFT ||
			messageID == GameplayMessage::COMBAT_MOVE_RIGHT)
		{
			m_isMovingObserved = true;
			MarkRulesByTrigger(HintTriggerKind::MoveBasic);
		}
		if (messageID == GameplayMessage::COMBAT_STOP_MOVEMENT)
		{
			m_isMovingObserved = false;
		}
		if (messageID == GameplayMessage::COMBAT_SPRINT_START && m_isMovingObserved && !m_obs.isGhost)
		{
			MarkRulesByTrigger(HintTriggerKind::SprintBasic);
		}
		if (messageID == GameplayMessage::COMBAT_ACTION_JUMP && !m_obs.isGhost)
		{
			MarkRulesByTrigger(HintTriggerKind::JumpBasic);
		}
		if (messageID == GameplayMessage::COMBAT_ACTION_DODGE && !m_obs.isGhost)
		{
			m_unblockedHitStreak = 0;
			MarkRulesByTrigger(HintTriggerKind::DodgeBasic);
			MarkRulesByTrigger(HintTriggerKind::TookUnblockedHits);
		}
		if (messageID == GameplayMessage::COMBAT_ACTION_BLOCK && !m_obs.isGhost)
		{
			m_unblockedHitStreak = 0;
			MarkRulesByTrigger(HintTriggerKind::CombatBlock);
			MarkRulesByTrigger(HintTriggerKind::TookUnblockedHits);
		}
		if (messageID == GameplayMessage::COMBAT_ACTION_ATTACK && !m_obs.isGhost)
		{
			if (m_obs.hasSpellChannel)
			{
				MarkRulesByTrigger(HintTriggerKind::MageCastSpell);
			}
			if (m_obs.isInCombat)
			{
				MarkRulesByTrigger(HintTriggerKind::CombatAttack);
			}
		}
		if (messageID == GameplayMessage::COMBAT_SLOT_CYCLE_UP ||
			messageID == GameplayMessage::COMBAT_SLOT_SELECT_1 ||
			messageID == GameplayMessage::COMBAT_SLOT_SELECT_2 ||
			messageID == GameplayMessage::COMBAT_SLOT_SELECT_3 ||
			messageID == GameplayMessage::COMBAT_SLOT_SELECT_4)
		{
			MarkRulesByTrigger(HintTriggerKind::HasSpellChannel);
		}

		// Dispatch data-driven reactive discovery callouts configured on this component.
		if (m_enableDiscoveryCallouts && m_obs.isGameplayActive)
		{
			for (const auto& callout : m_calloutRules)
			{
				if (callout.enabled && callout.messageID != 0 && callout.messageID == messageID)
				{
					TriggerDiscoveryCallout(callout.title, callout.detail, callout.accentColor, callout.duration);
					break;
				}
			}
		}
		for (auto& r : m_rules)
		{
			if (r.completionMessageID != 0 && r.completionMessageID == messageID)
			{
				r.completed = true;
			}
		}
	}

	bool ContextualHintComponent::IsRuleConditionMet(const HintRule& rule) const
	{
		// Avoid stacking a bottom text whisper while the first-time "Press [Q]" vessel dot is already on screen.
		const bool showingFirstPossessDot = (m_obs.hasNearbyPossessTarget && !m_hasCompletedFirstPossess && !m_obs.isSlingshotActive);
		if (showingFirstPossessDot && rule.triggerKind != HintTriggerKind::StaminaLocked)
		{
			return false;
		}

		switch (rule.triggerKind)
		{
		case HintTriggerKind::GhostPossess:
			return m_obs.isGhost && !m_hasCompletedFirstPossess;
		case HintTriggerKind::MoveBasic:
			return true;
		case HintTriggerKind::SprintBasic:
			return !m_obs.isGhost && !m_obs.hasSpellChannel && !m_obs.isInCombat;
		case HintTriggerKind::JumpBasic:
			return !m_obs.isGhost && !m_obs.hasSpellChannel && !m_obs.isInCombat;
		case HintTriggerKind::DodgeBasic:
			return !m_obs.isGhost && !m_obs.hasSpellChannel && !m_obs.isInCombat;
		case HintTriggerKind::MageCastSpell:
			return !m_obs.isGhost && m_obs.hasSpellChannel && !m_obs.isSlingshotActive;
		case HintTriggerKind::HasSpellChannel:
			return !m_obs.isGhost && m_obs.hasSpellChannel && !m_obs.isSlingshotActive;
		case HintTriggerKind::InCombatNoLockOn:
			return m_obs.isInCombat && !m_obs.isLockedOn && !m_obs.isGhost;
		case HintTriggerKind::CombatAttack:
			return m_obs.isInCombat && !m_obs.isGhost;
		case HintTriggerKind::CombatBlock:
			return m_obs.isInCombat && !m_obs.isGhost;
		case HintTriggerKind::CombatSoulSling:
			return m_obs.isInCombat && m_obs.hasRegisteredTargetVessel && !m_obs.isGhost && !m_obs.isSlingshotActive;
		case HintTriggerKind::StaminaLocked:
			return m_obs.isStaminaLocked && m_obs.hasRegisteredTargetVessel && !m_obs.isSlingshotActive;
		case HintTriggerKind::TookUnblockedHits:
			return m_obs.isInCombat && m_unblockedHitStreak >= 2;
		case HintTriggerKind::HasMultipleVessels:
			return false;
		case HintTriggerKind::VesselsTooCloseOnSling:
			return m_needsSpacingHint && m_obs.hasRegisteredTargetVessel && !m_obs.isSlingshotActive;
		case HintTriggerKind::None:
		default:
			return false;
		}
	}

	void ContextualHintComponent::Update(float deltaTime)
	{
		if (m_ruleTimers.size() != m_rules.size())
		{
			m_ruleTimers.assign(m_rules.size(), 0.0f);
		}

		const float safeDt = (deltaTime > 0.0f && deltaTime < 0.25f) ? deltaTime : 0.016f;
		m_dotPulseTime += safeDt;

		// Smoothly fade the blue Elden Ring dot on nearby possessable vessels and red dot on locked-on enemies/minions.
		const bool showVesselDot = m_obs.isGameplayActive && m_obs.hasNearbyPossessTarget && !m_obs.isSlingshotActive;
		const float targetVesselAlpha = showVesselDot ? 1.0f : 0.0f;
		m_dotAlpha += (targetVesselAlpha - m_dotAlpha) * std::min(1.0f, safeDt * 12.0f);

		const bool showEnemyDot = m_obs.isGameplayActive && m_obs.hasLockedTarget && !m_obs.isSlingshotActive;
		const float targetEnemyAlpha = showEnemyDot ? 1.0f : 0.0f;
		m_enemyDotAlpha += (targetEnemyAlpha - m_enemyDotAlpha) * std::min(1.0f, safeDt * 16.0f);

		// Tick reactive Discovery Callout banner smoothly even while control whispers are quiet.
		if (m_enableDiscoveryCallouts && m_obs.isGameplayActive && m_calloutTimer > 0.0f)
		{
			m_calloutTimer = std::max(0.0f, m_calloutTimer - safeDt);
			m_calloutAlpha = std::min(1.0f, m_calloutAlpha + m_fadeSpeed * safeDt);
		}
		else
		{
			m_calloutAlpha = std::max(0.0f, m_calloutAlpha - m_fadeSpeed * safeDt);
		}

		if (!m_enabled || !m_obs.isGameplayActive)
		{
			m_displayAlpha = std::max(0.0f, m_displayAlpha - m_fadeSpeed * safeDt);
			if (m_displayAlpha <= 0.001f) m_activeRuleIndex = -1;
			return;
		}

		int bestIndex = -1;
		for (int i = 0; i < static_cast<int>(m_rules.size()); ++i)
		{
			const HintRule& rule = m_rules[i];
			if (!rule.enabled || rule.completed)
			{
				m_ruleTimers[i] = 0.0f;
				continue;
			}
			if (IsRuleConditionMet(rule))
			{
				m_ruleTimers[i] += safeDt;
				if (bestIndex < 0 && m_ruleTimers[i] >= rule.hesitationDelay)
				{
					bestIndex = i;
				}
			}
			else
			{
				m_ruleTimers[i] = 0.0f;
			}
		}

		if (m_activeRuleIndex >= 0 && m_activeRuleIndex < static_cast<int>(m_rules.size()))
		{
			const HintRule& current = m_rules[m_activeRuleIndex];
			m_activeDisplayTimer += safeDt;
			if (!current.completed && m_activeDisplayTimer < current.minDisplayDuration && bestIndex < 0)
			{
				bestIndex = m_activeRuleIndex;
			}
			if (current.triggerKind == HintTriggerKind::VesselsTooCloseOnSling && m_activeDisplayTimer >= current.minDisplayDuration)
			{
				m_needsSpacingHint = false;
				m_rules[m_activeRuleIndex].completed = true;
				if (bestIndex == m_activeRuleIndex) bestIndex = -1;
			}
		}

		if (bestIndex >= 0)
		{
			if (bestIndex != m_activeRuleIndex)
			{
				m_activeRuleIndex = bestIndex;
				m_activeDisplayTimer = 0.0f;
			}
			m_displayAlpha = std::min(1.0f, m_displayAlpha + m_fadeSpeed * safeDt);
		}
		else
		{
			m_displayAlpha = std::max(0.0f, m_displayAlpha - m_fadeSpeed * safeDt);
			if (m_displayAlpha <= 0.001f)
			{
				m_activeRuleIndex = -1;
				m_activeDisplayTimer = 0.0f;
			}
		}
	}

	void ContextualHintComponent::DrawEldenRingDot(
		GameContext& gameContext,
		DirectX::SpriteBatch* spriteBatch,
		ID3D11Device* device,
		const D3D11_VIEWPORT& vp,
		float scaleX,
		float scaleY,
		const DirectX::SimpleMath::Vector3& worldPos,
		const DirectX::SimpleMath::Vector4& glowTint,
		float alpha,
		bool drawTutorialKeyQ
	)
	{
		if (alpha <= 0.01f || !gameContext.mainCamera) return;
		ID3D11ShaderResourceView* glowTex = GetOrCreateEldenDotGlowTexture(device);
		ID3D11ShaderResourceView* coreTex = GetOrCreateEldenDotCoreTexture(device);
		if (!glowTex || !coreTex) return;

		// Project the actor's torso center into 2D screen space matching UIComponent's perspective convention.
		const DirectX::SimpleMath::Matrix view = gameContext.mainCamera->GetView();
		const float aspect = (vp.Height > 0.0f) ? (vp.Width / vp.Height) : (kRefWidth / kRefHeight);
		float fov = gameContext.mainCamera->GetFov();
		if (fov <= 0.0f) fov = DirectX::XM_PIDIV4;
		const DirectX::SimpleMath::Matrix proj = DirectX::SimpleMath::Matrix::CreatePerspectiveFieldOfView(fov, aspect, 0.1f, 5000.0f);

		const DirectX::XMVECTOR projected = DirectX::XMVector3Project(
			DirectX::XMLoadFloat3(&worldPos),
			vp.TopLeftX,
			vp.TopLeftY,
			vp.Width,
			vp.Height,
			0.0f,
			1.0f,
			proj,
			view,
			DirectX::XMMatrixIdentity()
		);
		DirectX::SimpleMath::Vector3 screenPt;
		DirectX::XMStoreFloat3(&screenPt, projected);
		if (screenPt.z < 0.0f || screenPt.z > 1.0f) return;

		const float pulse = 1.0f + 0.08f * std::sin(m_dotPulseTime * 4.2f);
		const float size = m_dotSizePx * std::min(scaleX, scaleY) * pulse;
		RECT dotRect = {
			static_cast<LONG>(screenPt.x - size * 0.5f),
			static_cast<LONG>(screenPt.y - size * 0.5f),
			static_cast<LONG>(screenPt.x + size * 0.5f),
			static_cast<LONG>(screenPt.y + size * 0.5f)
		};

		// Layer colored radial glow underneath a crisp pure-white pinhole core (Elden Ring lock-on look).
		const DirectX::SimpleMath::Vector4 glowCol(glowTint.x, glowTint.y, glowTint.z, glowTint.w * alpha);
		const DirectX::SimpleMath::Vector4 coreCol(1.0f, 1.0f, 1.0f, alpha);
		spriteBatch->Draw(glowTex, dotRect, nullptr, glowCol);
		spriteBatch->Draw(coreTex, dotRect, nullptr, coreCol);

		// Show a clean lightweight prompt beneath the blue vessel dot whenever the nearby vessel is not yet registered.
		const bool needsRegistrationPrompt = (!m_hasCompletedFirstPossess || !m_obs.nearbyPossessIsRegistered);
		DirectX::SpriteFont* promptFont = m_bodyFont ? m_bodyFont.get() : m_font.get();
		if (drawTutorialKeyQ && m_enabled && needsRegistrationPrompt && promptFont && !m_firstPossessLabel.empty())
		{
			const std::string promptText = m_hasCompletedFirstPossess ? "Register [Q]" : m_firstPossessLabel;
			const float qScale = (promptFont == m_bodyFont.get())
				? (std::min(scaleX, scaleY) * 0.68f)
				: (std::min(scaleX, scaleY) * 0.25f);
			const std::wstring wPrompt = StringUtils::ToWString(promptText);
			const DirectX::SimpleMath::Vector2 qSize = DirectX::SimpleMath::Vector2(promptFont->MeasureString(wPrompt.c_str())) * qScale;
			const DirectX::SimpleMath::Vector2 qPos(screenPt.x - qSize.x * 0.5f, screenPt.y + size * 0.50f);
			const DirectX::SimpleMath::Vector4 shadowCol(0.0f, 0.0f, 0.0f, 0.82f * alpha);
			const DirectX::SimpleMath::Vector4 qCol(0.95f, 0.94f, 0.90f, 0.94f * alpha);
			promptFont->DrawString(spriteBatch, wPrompt.c_str(), DirectX::SimpleMath::Vector2(qPos.x + 1.0f, qPos.y + 1.0f), shadowCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, qScale);
			promptFont->DrawString(spriteBatch, wPrompt.c_str(), qPos, qCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, qScale);
		}
	}

	void ContextualHintComponent::Draw2D(GameContext& gameContext)
	{
		if (!gameContext.showUI || gameContext.isSceneViewPass) return;

		const bool hasVesselDot = (m_dotAlpha > 0.01f);
		const bool hasEnemyDot = (m_enemyDotAlpha > 0.01f);
		const bool hasCallout = (m_enableDiscoveryCallouts && m_calloutAlpha > 0.01f && !m_calloutTitle.empty());
		const bool hasWhisper = (m_enabled && m_displayAlpha > 0.01f &&
			m_activeRuleIndex >= 0 && m_activeRuleIndex < static_cast<int>(m_rules.size()));
		if (!hasVesselDot && !hasEnemyDot && !hasCallout && !hasWhisper) return;

		ID3D11DeviceContext* context = gameContext.deviceResources.GetD3DDeviceContext();
		ID3D11Device* device = gameContext.deviceResources.GetD3DDevice();
		DirectX::SpriteBatch* spriteBatch = gameContext.spriteBatch;
		if (!context || !device || !spriteBatch) return;

		if (m_cachedDevice != device)
		{
			m_cachedDevice = device;
			m_font.reset();
			m_bodyFont.reset();
		}
		if (!m_font && !m_spriteFontPath.empty())
		{
			m_font = UIComponent::GetOrCreateFont(device, StringUtils::ToWString(m_spriteFontPath));
		}
		if (!m_bodyFont && !m_bodyFontPath.empty())
		{
			m_bodyFont = UIComponent::GetOrCreateFont(device, StringUtils::ToWString(m_bodyFontPath));
		}
		DirectX::SpriteFont* bodyFont = m_bodyFont ? m_bodyFont.get() : m_font.get();

		D3D11_VIEWPORT vp = {};
		if (gameContext.gameViewport.Width > 0.0f && gameContext.gameViewport.Height > 0.0f)
		{
			vp = gameContext.gameViewport;
		}
		else
		{
			UINT numVp = 1;
			context->RSGetViewports(&numVp, &vp);
			if (vp.Width <= 0.0f || vp.Height <= 0.0f)
			{
				vp = gameContext.deviceResources.GetScreenViewport();
			}
		}

		const float scaleX = vp.Width / kRefWidth;
		const float scaleY = vp.Height / kRefHeight;

		spriteBatch->Begin(DirectX::SpriteSortMode_Deferred, gameContext.commonStates.NonPremultiplied());

		if (hasVesselDot)
		{
			DrawEldenRingDot(gameContext, spriteBatch, device, vp, scaleX, scaleY, m_dotWorldPos + m_vesselDotOffset, m_dotTint, m_dotAlpha, true);
		}
		if (hasEnemyDot)
		{
			DrawEldenRingDot(gameContext, spriteBatch, device, vp, scaleX, scaleY, m_enemyDotWorldPos + m_enemyDotOffset, m_enemyDotTint, m_enemyDotAlpha, false);
		}

		if (hasCallout && m_font && bodyFont)
		{
			ID3D11ShaderResourceView* featherTex = GetOrCreateFeatherStripTexture(device);
			ID3D11ShaderResourceView* diamondTex = GetOrCreateHintDiamondTexture(device);
			if (featherTex && diamondTex)
			{
				// Match the exact minimalist Soulslike visual language of the top-center phase header.
				const float minScale = std::min(scaleX, scaleY);
				const float titleScale = minScale * 0.28f;
				const float detailScale = (bodyFont == m_bodyFont.get()) ? (minScale * 0.68f) : (minScale * 0.24f);
				const std::wstring wTitle = StringUtils::ToWString(m_calloutTitle);
				const std::wstring wDetail = StringUtils::ToWString(m_calloutDetail);

				const DirectX::SimpleMath::Vector2 titleSize = DirectX::SimpleMath::Vector2(m_font->MeasureString(wTitle.c_str())) * titleScale;
				const DirectX::SimpleMath::Vector2 detailSize = wDetail.empty()
					? DirectX::SimpleMath::Vector2::Zero
					: DirectX::SimpleMath::Vector2(bodyFont->MeasureString(wDetail.c_str())) * detailScale;

				const float cx = vp.TopLeftX + m_anchorCenterX * scaleX;
				const float topY = vp.TopLeftY + m_calloutAnchorY * scaleY;
				const float contentW = std::max(titleSize.x, detailSize.x);
				const float mistW = std::max(contentW + 140.0f * scaleX, 300.0f * scaleX);
				const float ruleW = std::max(titleSize.x + 86.0f * scaleX, 200.0f * scaleX);
				const float mistH = titleSize.y + (wDetail.empty() ? 16.0f : (detailSize.y + 26.0f)) * scaleY;

				RECT mistRect = {
					static_cast<LONG>(cx - mistW * 0.5f),
					static_cast<LONG>(topY - 5.0f * scaleY),
					static_cast<LONG>(cx + mistW * 0.5f),
					static_cast<LONG>(topY + mistH)
				};

				const float ruleY = topY + titleSize.y + 5.0f * scaleY;
				const LONG ruleT = std::max<LONG>(1, static_cast<LONG>(1.5f * minScale));
				RECT ruleRect = {
					static_cast<LONG>(cx - ruleW * 0.5f),
					static_cast<LONG>(ruleY),
					static_cast<LONG>(cx + ruleW * 0.5f),
					static_cast<LONG>(ruleY + ruleT)
				};

				const float dSize = 8.0f * minScale;
				RECT diamondRect = {
					static_cast<LONG>(cx - dSize * 0.5f),
					static_cast<LONG>(ruleY + ruleT * 0.5f - dSize * 0.5f),
					static_cast<LONG>(cx + dSize * 0.5f),
					static_cast<LONG>(ruleY + ruleT * 0.5f + dSize * 0.5f)
				};

				const float a = m_calloutAlpha;
				const DirectX::SimpleMath::Vector4 mistCol(0.03f, 0.03f, 0.04f, 0.44f * a);
				const DirectX::SimpleMath::Vector4 accentCol(m_calloutAccent.x, m_calloutAccent.y, m_calloutAccent.z, 0.96f * a);
				const DirectX::SimpleMath::Vector4 ruleCol(m_calloutAccent.x, m_calloutAccent.y, m_calloutAccent.z, 0.68f * a);
				const DirectX::SimpleMath::Vector4 detailCol(0.95f, 0.94f, 0.91f, 0.92f * a);
				const DirectX::SimpleMath::Vector4 shadowCol(0.0f, 0.0f, 0.0f, 0.78f * a);

				spriteBatch->Draw(featherTex, mistRect, nullptr, mistCol);
				spriteBatch->Draw(featherTex, ruleRect, nullptr, ruleCol);
				spriteBatch->Draw(diamondTex, diamondRect, nullptr, accentCol);

				const DirectX::SimpleMath::Vector2 titlePos(cx - titleSize.x * 0.5f, topY);
				m_font->DrawString(spriteBatch, wTitle.c_str(), DirectX::SimpleMath::Vector2(titlePos.x + 1.0f, titlePos.y + 1.0f), shadowCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, titleScale);
				m_font->DrawString(spriteBatch, wTitle.c_str(), titlePos, accentCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, titleScale);

				if (!wDetail.empty())
				{
					const DirectX::SimpleMath::Vector2 detailPos(cx - detailSize.x * 0.5f, ruleY + 7.0f * scaleY);
					bodyFont->DrawString(spriteBatch, wDetail.c_str(), DirectX::SimpleMath::Vector2(detailPos.x + 1.0f, detailPos.y + 1.0f), shadowCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, detailScale);
					bodyFont->DrawString(spriteBatch, wDetail.c_str(), detailPos, detailCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, detailScale);
				}
			}
		}

		// Quietly step aside while a Discovery Callout is showing so bottom-center never stacks two banners.
		if (hasWhisper && !hasCallout && bodyFont)
		{
			ID3D11ShaderResourceView* featherTex = GetOrCreateFeatherStripTexture(device);
			ID3D11ShaderResourceView* diamondTex = GetOrCreateHintDiamondTexture(device);
			if (featherTex && diamondTex)
			{
				const float minScale = std::min(scaleX, scaleY);
				const float textScale = (bodyFont == m_bodyFont.get()) ? (minScale * 0.70f) : (minScale * 0.26f);
				const HintRule& rule = m_rules[m_activeRuleIndex];
				const std::wstring wGlyph = StringUtils::ToWString("[" + rule.keyGlyph + "]");
				const std::wstring wMsg = StringUtils::ToWString(rule.message);

				const DirectX::SimpleMath::Vector2 glyphSize = DirectX::SimpleMath::Vector2(bodyFont->MeasureString(wGlyph.c_str())) * textScale;
				const DirectX::SimpleMath::Vector2 msgSize = DirectX::SimpleMath::Vector2(bodyFont->MeasureString(wMsg.c_str())) * textScale;

				const float dSize = 6.5f * minScale;
				const float gapX = 12.0f * scaleX;
				const float contentW = glyphSize.x + gapX + dSize + gapX + msgSize.x;
				const float contentH = std::max(glyphSize.y, msgSize.y);

				// Feathered smoke strip with clean inline [Key] <> Action typography (zero thick boxes, zero heavy bold text).
				const float stripW = std::max(contentW + 120.0f * scaleX, 220.0f * scaleX);
				const float stripH = contentH + 14.0f * scaleY;
				const float cx = vp.TopLeftX + m_anchorCenterX * scaleX;
				const float topY = vp.TopLeftY + m_anchorY * scaleY;

				RECT stripRect = {
					static_cast<LONG>(cx - stripW * 0.5f),
					static_cast<LONG>(topY),
					static_cast<LONG>(cx + stripW * 0.5f),
					static_cast<LONG>(topY + stripH)
				};

				const float contentLeft = cx - contentW * 0.5f;
				const float midY = topY + stripH * 0.5f;
				const float dCenterX = contentLeft + glyphSize.x + gapX + dSize * 0.5f;
				RECT diamondRect = {
					static_cast<LONG>(dCenterX - dSize * 0.5f),
					static_cast<LONG>(midY - dSize * 0.5f),
					static_cast<LONG>(dCenterX + dSize * 0.5f),
					static_cast<LONG>(midY + dSize * 0.5f)
				};

				const float a = m_displayAlpha;
				const DirectX::SimpleMath::Vector4 mistCol(0.03f, 0.03f, 0.04f, 0.42f * a);
				const DirectX::SimpleMath::Vector4 goldCol(0.96f, 0.86f, 0.60f, 0.96f * a);
				const DirectX::SimpleMath::Vector4 msgTextCol(0.95f, 0.94f, 0.91f, 0.92f * a);
				const DirectX::SimpleMath::Vector4 shadowCol(0.0f, 0.0f, 0.0f, 0.78f * a);

				spriteBatch->Draw(featherTex, stripRect, nullptr, mistCol);
				spriteBatch->Draw(diamondTex, diamondRect, nullptr, goldCol);

				const DirectX::SimpleMath::Vector2 glyphPos(contentLeft, topY + (stripH - glyphSize.y) * 0.5f);
				const DirectX::SimpleMath::Vector2 msgPos(contentLeft + glyphSize.x + gapX + dSize + gapX, topY + (stripH - msgSize.y) * 0.5f);

				bodyFont->DrawString(spriteBatch, wGlyph.c_str(), DirectX::SimpleMath::Vector2(glyphPos.x + 1.0f, glyphPos.y + 1.0f), shadowCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, textScale);
				bodyFont->DrawString(spriteBatch, wGlyph.c_str(), glyphPos, goldCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, textScale);
				bodyFont->DrawString(spriteBatch, wMsg.c_str(), DirectX::SimpleMath::Vector2(msgPos.x + 1.0f, msgPos.y + 1.0f), shadowCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, textScale);
				bodyFont->DrawString(spriteBatch, wMsg.c_str(), msgPos, msgTextCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, textScale);
			}
		}

		spriteBatch->End();
	}

	nlohmann::json ContextualHintComponent::Serialize()
	{
		nlohmann::json data = IComponent::Serialize();
		data["Enabled"] = m_enabled;
		data["MinStrategicSpacing"] = m_minStrategicSpacing;
		data["DotSizePx"] = m_dotSizePx;
		data["VesselDotOffset"] = { m_vesselDotOffset.x, m_vesselDotOffset.y, m_vesselDotOffset.z };
		data["EnemyDotOffset"] = { m_enemyDotOffset.x, m_enemyDotOffset.y, m_enemyDotOffset.z };
		data["FirstPossessLabel"] = m_firstPossessLabel;
		data["DotTint"] = { m_dotTint.x, m_dotTint.y, m_dotTint.z, m_dotTint.w };
		data["EnemyDotTint"] = { m_enemyDotTint.x, m_enemyDotTint.y, m_enemyDotTint.z, m_enemyDotTint.w };
		data["AnchorCenterX"] = m_anchorCenterX;
		data["AnchorY"] = m_anchorY;
		data["EnableDiscoveryCallouts"] = m_enableDiscoveryCallouts;
		data["CalloutAnchorY"] = m_calloutAnchorY;
		data["FontScale"] = m_fontScale;
		data["FadeSpeed"] = m_fadeSpeed;
		data["SpriteFontPath"] = m_spriteFontPath;
		data["BodyFontPath"] = m_bodyFontPath;
		nlohmann::json rulesArr = nlohmann::json::array();
		for (const auto& r : m_rules)
		{
			nlohmann::json rj;
			rj["Id"] = r.id;
			rj["TriggerKind"] = static_cast<int>(r.triggerKind);
			rj["KeyGlyph"] = r.keyGlyph;
			rj["Message"] = r.message;
			rj["HesitationDelay"] = r.hesitationDelay;
			rj["MinDisplayDuration"] = r.minDisplayDuration;
			rj["CompletionMessageID"] = r.completionMessageID;
			rj["Enabled"] = r.enabled;
			rulesArr.push_back(std::move(rj));
		}
		data["Rules"] = rulesArr;
		nlohmann::json calloutsArr = nlohmann::json::array();
		for (const auto& c : m_calloutRules)
		{
			nlohmann::json cj;
			cj["Id"] = c.id;
			cj["MessageID"] = c.messageID;
			cj["Title"] = c.title;
			cj["Detail"] = c.detail;
			cj["AccentColor"] = { c.accentColor.x, c.accentColor.y, c.accentColor.z, c.accentColor.w };
			cj["Duration"] = c.duration;
			cj["Enabled"] = c.enabled;
			calloutsArr.push_back(std::move(cj));
		}
		data["DiscoveryCallouts"] = calloutsArr;
		return data;
	}

	void ContextualHintComponent::Deserialize(const nlohmann::json& data)
	{
		IComponent::Deserialize(data);
		m_enabled = data.value("Enabled", true);
		m_minStrategicSpacing = std::max(5.0f, data.value("MinStrategicSpacing", 25.0f));
		m_dotSizePx = std::clamp(data.value("DotSizePx", 28.0f), 8.0f, 64.0f);
		if (data.contains("VesselDotOffset") && data["VesselDotOffset"].is_array() && data["VesselDotOffset"].size() >= 3)
		{
			m_vesselDotOffset = DirectX::SimpleMath::Vector3(
				data["VesselDotOffset"][0].get<float>(),
				data["VesselDotOffset"][1].get<float>(),
				data["VesselDotOffset"][2].get<float>()
			);
		}
		if (data.contains("EnemyDotOffset") && data["EnemyDotOffset"].is_array() && data["EnemyDotOffset"].size() >= 3)
		{
			m_enemyDotOffset = DirectX::SimpleMath::Vector3(
				data["EnemyDotOffset"][0].get<float>(),
				data["EnemyDotOffset"][1].get<float>(),
				data["EnemyDotOffset"][2].get<float>()
			);
		}
		m_firstPossessLabel = data.value("FirstPossessLabel", std::string("Press [Q]"));
		if (data.contains("DotTint") && data["DotTint"].is_array() && data["DotTint"].size() >= 4)
		{
			m_dotTint = DirectX::SimpleMath::Vector4(
				data["DotTint"][0].get<float>(),
				data["DotTint"][1].get<float>(),
				data["DotTint"][2].get<float>(),
				data["DotTint"][3].get<float>()
			);
		}
		if (data.contains("EnemyDotTint") && data["EnemyDotTint"].is_array() && data["EnemyDotTint"].size() >= 4)
		{
			m_enemyDotTint = DirectX::SimpleMath::Vector4(
				data["EnemyDotTint"][0].get<float>(),
				data["EnemyDotTint"][1].get<float>(),
				data["EnemyDotTint"][2].get<float>(),
				data["EnemyDotTint"][3].get<float>()
			);
		}
		m_anchorCenterX = data.value("AnchorCenterX", 640.0f);
		m_anchorY = data.value("AnchorY", 646.0f);
		m_enableDiscoveryCallouts = data.value("EnableDiscoveryCallouts", true);
		m_calloutAnchorY = data.value("CalloutAnchorY", 568.0f);
		m_fontScale = std::clamp(data.value("FontScale", 0.28f), 0.15f, 2.0f);
		m_fadeSpeed = std::max(0.5f, data.value("FadeSpeed", 6.5f));
		m_spriteFontPath = data.value("SpriteFontPath", std::string("Resources/Font/Cinzel-Bold.spritefont"));
		m_bodyFontPath = data.value("BodyFontPath", std::string("Resources/Font/SegoeUI_18.spritefont"));

		if (data.contains("Rules") && data["Rules"].is_array())
		{
			m_rulesLoadedFromData = true;
			m_rules.clear();
			for (const auto& rj : data["Rules"])
			{
				HintRule r;
				r.id = rj.value("Id", std::string("hint"));
				r.triggerKind = static_cast<HintTriggerKind>(std::clamp(rj.value("TriggerKind", 0), 0, 15));
				r.keyGlyph = rj.value("KeyGlyph", std::string(""));
				r.message = rj.value("Message", std::string(""));
				r.hesitationDelay = std::max(0.0f, rj.value("HesitationDelay", 2.0f));
				r.minDisplayDuration = std::max(0.2f, rj.value("MinDisplayDuration", 2.2f));
				r.completionMessageID = rj.value("CompletionMessageID", static_cast<Message::MessageID>(0));
				r.enabled = rj.value("Enabled", true);
				r.completed = false;
				m_rules.push_back(std::move(r));
			}
		}
		else
		{
			m_rulesLoadedFromData = false;
			m_rules.clear();
		}

		if (data.contains("DiscoveryCallouts") && data["DiscoveryCallouts"].is_array())
		{
			m_calloutsLoadedFromData = true;
			m_calloutRules.clear();
			for (const auto& cj : data["DiscoveryCallouts"])
			{
				DiscoveryCalloutRule c;
				c.id = cj.value("Id", std::string("callout"));
				c.messageID = cj.value("MessageID", static_cast<Message::MessageID>(0));
				c.title = cj.value("Title", std::string(""));
				c.detail = cj.value("Detail", std::string(""));
				if (cj.contains("AccentColor") && cj["AccentColor"].is_array() && cj["AccentColor"].size() >= 4)
				{
					c.accentColor = DirectX::SimpleMath::Vector4(
						cj["AccentColor"][0].get<float>(),
						cj["AccentColor"][1].get<float>(),
						cj["AccentColor"][2].get<float>(),
						cj["AccentColor"][3].get<float>()
					);
				}
				c.duration = std::max(0.5f, cj.value("Duration", 2.5f));
				c.enabled = cj.value("Enabled", true);
				m_calloutRules.push_back(std::move(c));
			}
		}
		else
		{
			m_calloutsLoadedFromData = false;
			m_calloutRules.clear();
		}

		m_ruleTimers.assign(m_rules.size(), 0.0f);
		m_activeRuleIndex = -1;
		m_activeDisplayTimer = 0.0f;
		m_displayAlpha = 0.0f;
		m_dotAlpha = 0.0f;
		m_font.reset();
		m_bodyFont.reset();
	}

#if HEIN_WITH_EDITOR
	void ContextualHintComponent::OnInspectorGUI(GameContext& /*gameContext*/)
	{
		if (!ImGui::CollapsingHeader("Contextual Hint Component", ImGuiTreeNodeFlags_DefaultOpen)) return;

		ImGui::Checkbox("Tutorial Hints Enabled", &m_enabled);
		ImGui::Checkbox("Discovery Callouts Enabled", &m_enableDiscoveryCallouts);
		ImGui::DragFloat("Callout Anchor Y", &m_calloutAnchorY, 1.0f, 0.0f, kRefHeight, "%.0f");
		ImGui::DragFloat("Reticle Dot Size (px)", &m_dotSizePx, 0.5f, 8.0f, 64.0f, "%.0f");
		ImGui::DragFloat3("Vessel Dot Offset", &m_vesselDotOffset.x, 0.25f, -50.0f, 50.0f, "%.1f");
		ImGui::DragFloat3("Enemy Dot Offset", &m_enemyDotOffset.x, 0.25f, -50.0f, 50.0f, "%.1f");
		char possessLabelBuf[64];
		sprintf_s(possessLabelBuf, "%s", m_firstPossessLabel.c_str());
		if (ImGui::InputText("First Possess Label", possessLabelBuf, sizeof(possessLabelBuf)))
		{
			m_firstPossessLabel = possessLabelBuf;
		}
		ImGui::ColorEdit4("Vessel Dot Color (Blue)", &m_dotTint.x);
		ImGui::ColorEdit4("Enemy Dot Color (Red)", &m_enemyDotTint.x);
		ImGui::DragFloat("Min Vessel Spacing", &m_minStrategicSpacing, 1.0f, 5.0f, 200.0f, "%.0f");
		ImGui::DragFloat("Anchor Center X", &m_anchorCenterX, 1.0f, 0.0f, kRefWidth, "%.0f");
		ImGui::DragFloat("Anchor Y", &m_anchorY, 1.0f, 0.0f, kRefHeight, "%.0f");
		ImGui::DragFloat("Font Scale", &m_fontScale, 0.01f, 0.15f, 1.5f, "%.2f");
		ImGui::DragFloat("Fade Speed", &m_fadeSpeed, 0.2f, 0.5f, 20.0f, "%.1f");

		if (ImGui::SmallButton("Reset Learned Hints")) ResetProgress();
		ImGui::SameLine();
		if (ImGui::SmallButton("Load Dual Hint Presets")) ApplyDefaultDualHintRules();
		ImGui::SameLine();
		if (ImGui::SmallButton("+ Add Hint"))
		{
			HintRule r;
			r.id = "custom_hint_" + std::to_string(m_rules.size() + 1);
			r.keyGlyph = "Key";
			r.message = "Action";
			m_rules.push_back(std::move(r));
			m_ruleTimers.assign(m_rules.size(), 0.0f);
		}

		const char* triggerNames[] = {
			"None", "GhostPossess", "StaminaLocked", "InCombatNoLockOn",
			"TookUnblockedHits", "HasMultipleVessels", "VesselsTooCloseOnSling", "HasSpellChannel",
			"MoveBasic", "SprintBasic", "JumpBasic", "DodgeBasic",
			"MageCastSpell", "CombatAttack", "CombatBlock", "CombatSoulSling"
		};
		int removeHintIndex = -1;
		for (int i = 0; i < static_cast<int>(m_rules.size()); ++i)
		{
			HintRule& r = m_rules[i];
			ImGui::PushID(i);
			char header[128];
			sprintf_s(header, "[%s] %s%s", r.keyGlyph.c_str(), r.id.c_str(), r.completed ? " (Done)" : "");
			if (ImGui::TreeNode(header))
			{
				ImGui::Checkbox("Enabled", &r.enabled);
				ImGui::SameLine();
				ImGui::Checkbox("Completed", &r.completed);
				ImGui::SameLine();
				if (ImGui::SmallButton("Remove")) removeHintIndex = i;
				int tk = static_cast<int>(r.triggerKind);
				if (ImGui::Combo("Trigger", &tk, triggerNames, 16))
				{
					r.triggerKind = static_cast<HintTriggerKind>(tk);
				}
				char glyphBuf[64];
				sprintf_s(glyphBuf, "%s", r.keyGlyph.c_str());
				if (ImGui::InputText("Key Glyph", glyphBuf, sizeof(glyphBuf))) r.keyGlyph = glyphBuf;
				char msgBuf[160];
				sprintf_s(msgBuf, "%s", r.message.c_str());
				if (ImGui::InputText("Message", msgBuf, sizeof(msgBuf))) r.message = msgBuf;
				ImGui::DragFloat("Hesitation Delay (s)", &r.hesitationDelay, 0.1f, 0.0f, 20.0f);
				ImGui::DragFloat("Min Display (s)", &r.minDisplayDuration, 0.1f, 0.2f, 15.0f);
				ImGui::TreePop();
			}
			ImGui::PopID();
		}
		if (removeHintIndex >= 0 && removeHintIndex < static_cast<int>(m_rules.size()))
		{
			m_rules.erase(m_rules.begin() + removeHintIndex);
			m_ruleTimers.assign(m_rules.size(), 0.0f);
			m_activeRuleIndex = -1;
		}

		ImGui::Separator();
		ImGui::Text("Discovery Callouts (Combat & Event Banners)");
		if (ImGui::SmallButton("+ Add Callout"))
		{
			DiscoveryCalloutRule c;
			c.id = "custom_callout_" + std::to_string(m_calloutRules.size() + 1);
			c.messageID = GameplayMessage::COMBAT_PERFECT_PARRY;
			c.title = "C A L L O U T";
			c.detail = "Event detail text";
			m_calloutRules.push_back(std::move(c));
		}
		ImGui::SameLine();
		if (ImGui::SmallButton("Load Callout Presets")) ApplyDefaultDiscoveryCallouts();

		struct CalloutEventPreset
		{
			const char* label;
			Message::MessageID id;
		};
		static const CalloutEventPreset kEventPresets[] = {
			{ "Custom / Other", 0 },
			{ "Perfect Parry (1023)", GameplayMessage::COMBAT_PERFECT_PARRY },
			{ "Partial Parry (1024)", GameplayMessage::COMBAT_PARTIAL_PARRY },
			{ "Parry Lockout (1025)", GameplayMessage::COMBAT_PARTIAL_PARRY_LOCKOUT },
			{ "Guard Break (1026)", GameplayMessage::COMBAT_GUARD_BREAK },
			{ "Guard Counter (1027)", GameplayMessage::COMBAT_GUARD_COUNTER },
			{ "Stamina Exhausted (1028)", GameplayMessage::COMBAT_STAMINA_EXHAUSTED },
			{ "Soul Sling Surge (1029)", GameplayMessage::COMBAT_SOUL_SLING_SURGE },
			{ "Soul Sling Near Miss (1030)", GameplayMessage::COMBAT_SOUL_SLING_NEAR_MISS },
			{ "Soul Sling Intercept (1031)", GameplayMessage::COMBAT_SOUL_SLING_INTERCEPT },
			{ "Soul Sling Linger Bait (1032)", GameplayMessage::COMBAT_SOUL_SLING_LINGER_BAIT }
		};
		constexpr int kEventPresetCount = static_cast<int>(sizeof(kEventPresets) / sizeof(kEventPresets[0]));

		int removeCalloutIndex = -1;
		for (int i = 0; i < static_cast<int>(m_calloutRules.size()); ++i)
		{
			DiscoveryCalloutRule& c = m_calloutRules[i];
			ImGui::PushID(10000 + i);
			char header[160];
			sprintf_s(header, "[%u] %s%s", static_cast<unsigned int>(c.messageID), c.id.c_str(), c.enabled ? "" : " (Off)");
			if (ImGui::TreeNode(header))
			{
				ImGui::Checkbox("Enabled", &c.enabled);
				ImGui::SameLine();
				if (ImGui::SmallButton("Test Banner"))
				{
					TriggerDiscoveryCallout(c.title, c.detail, c.accentColor, c.duration);
				}
				ImGui::SameLine();
				if (ImGui::SmallButton("Remove")) removeCalloutIndex = i;

				char idBuf[64];
				sprintf_s(idBuf, "%s", c.id.c_str());
				if (ImGui::InputText("Id", idBuf, sizeof(idBuf))) c.id = idBuf;

				int presetIdx = 0;
				for (int p = 1; p < kEventPresetCount; ++p)
				{
					if (kEventPresets[p].id == c.messageID)
					{
						presetIdx = p;
						break;
					}
				}
				if (ImGui::BeginCombo("Event Message", kEventPresets[presetIdx].label))
				{
					for (int p = 0; p < kEventPresetCount; ++p)
					{
						const bool selected = (p == presetIdx);
						if (ImGui::Selectable(kEventPresets[p].label, selected))
						{
							if (p > 0) c.messageID = kEventPresets[p].id;
						}
						if (selected) ImGui::SetItemDefaultFocus();
					}
					ImGui::EndCombo();
				}
				int rawMsgId = static_cast<int>(c.messageID);
				if (ImGui::InputInt("Message ID", &rawMsgId))
				{
					c.messageID = static_cast<Message::MessageID>(std::max(0, rawMsgId));
				}

				char titleBuf[160];
				sprintf_s(titleBuf, "%s", c.title.c_str());
				if (ImGui::InputText("Title", titleBuf, sizeof(titleBuf))) c.title = titleBuf;

				char detailBuf[200];
				sprintf_s(detailBuf, "%s", c.detail.c_str());
				if (ImGui::InputText("Detail", detailBuf, sizeof(detailBuf))) c.detail = detailBuf;

				ImGui::ColorEdit4("Accent Color", &c.accentColor.x);
				ImGui::DragFloat("Duration (s)", &c.duration, 0.1f, 0.5f, 10.0f, "%.1f");
				ImGui::TreePop();
			}
			ImGui::PopID();
		}
		if (removeCalloutIndex >= 0 && removeCalloutIndex < static_cast<int>(m_calloutRules.size()))
		{
			m_calloutRules.erase(m_calloutRules.begin() + removeCalloutIndex);
		}
	}
#else
	void ContextualHintComponent::OnInspectorGUI(GameContext& /*gameContext*/) {}
#endif
}
