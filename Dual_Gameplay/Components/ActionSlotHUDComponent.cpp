#include "pch.h"
#include "ActionSlotHUDComponent.h"
#include "EquipmentLoadoutComponent.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "../../External/Engine/Common/StringUtils.h"
#include "../../External/Engine/Components/StaticModelComponent.h"
#include "../../External/Engine/Components/UIButtonComponent.h"
#include "../../External/Engine/DebugingTools/DebugUIManager.h"
#include "../../External/Engine/Entities/Actor.h"
#include "../../External/Engine/Framework/Game.h"
#if HEIN_WITH_EDITOR
#include "../../External/Engine/ImGui/imgui.h"
#include "../../External/Engine/ImGui/ImGuizmo.h"
#endif
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <unordered_map>

namespace HEIN
{
	static Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> s_actionSlotWhiteTex;
	static std::unordered_map<std::string, Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> s_actionSlotCrestCache;
	static bool s_actionSlotCleanupRegistered = false;

	static void EnsureActionSlotCleanupCallback()
	{
		if (!s_actionSlotCleanupRegistered)
		{
			s_actionSlotCleanupRegistered = true;
			Game::RegisterDeviceCleanupCallback([]()
			{
				s_actionSlotWhiteTex.Reset();
				s_actionSlotCrestCache.clear();
			});
		}
	}

	static ID3D11ShaderResourceView* GetOrCreateWhiteTexture(ID3D11Device* device)
	{
		if (!device) return nullptr;
		EnsureActionSlotCleanupCallback();
		if (s_actionSlotWhiteTex) return s_actionSlotWhiteTex.Get();

		const uint32_t pixel = 0xFFFFFFFFu;
		D3D11_TEXTURE2D_DESC desc = {};
		desc.Width = 1;
		desc.Height = 1;
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_IMMUTABLE;
		desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

		D3D11_SUBRESOURCE_DATA initData = {};
		initData.pSysMem = &pixel;
		initData.SysMemPitch = sizeof(uint32_t);

		Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
		if (FAILED(device->CreateTexture2D(&desc, &initData, tex.GetAddressOf()))) return nullptr;
		if (FAILED(device->CreateShaderResourceView(tex.Get(), nullptr, s_actionSlotWhiteTex.GetAddressOf()))) return nullptr;
		return s_actionSlotWhiteTex.Get();
	}

	static float DistToSegment(float px, float py, float ax, float ay, float bx, float by)
	{
		const float vx = bx - ax;
		const float vy = by - ay;
		const float wx = px - ax;
		const float wy = py - ay;
		const float vv = vx * vx + vy * vy;
		const float t = (vv > 1e-5f) ? std::clamp((wx * vx + wy * vy) / vv, 0.0f, 1.0f) : 0.0f;
		const float dx = px - (ax + t * vx);
		const float dy = py - (ay + t * vy);
		return std::sqrt(dx * dx + dy * dy);
	}

	static ID3D11ShaderResourceView* GetOrCreateProceduralCrest(ID3D11Device* device, const std::string& style)
	{
		if (!device) return nullptr;
		EnsureActionSlotCleanupCallback();
		const std::string key = style.empty() ? std::string("Empty") : style;
		auto found = s_actionSlotCrestCache.find(key);
		if (found != s_actionSlotCrestCache.end() && found->second)
		{
			return found->second.Get();
		}

		constexpr int kSize = 64;
		std::vector<uint32_t> pixels(kSize * kSize, 0u);

		for (int py = 0; py < kSize; ++py)
		{
			for (int px = 0; px < kSize; ++px)
			{
				const float u = (static_cast<float>(px) + 0.5f) / static_cast<float>(kSize) * 2.0f - 1.0f;
				const float v = (static_cast<float>(py) + 0.5f) / static_cast<float>(kSize) * 2.0f - 1.0f;
				const float r = std::sqrt(u * u + v * v);
				float alpha = 0.0f;

				if (key == "Sword" || key == "Greatsword")
				{
					// Diagonal blade + crossguard + grip silhouette rotated 45 deg
					const float bladeThick = (key == "Greatsword") ? 0.095f : 0.055f;
					const float dBlade = DistToSegment(u, v, -0.58f, 0.58f, 0.56f, -0.56f);
					const float dGuard = DistToSegment(u, v, -0.46f, 0.14f, -0.14f, 0.46f);
					const float dGrip = DistToSegment(u, v, -0.62f, 0.62f, -0.32f, 0.32f);
					const float dPommel = std::sqrt((u + 0.65f) * (u + 0.65f) + (v - 0.65f) * (v - 0.65f));
					if (dBlade < bladeThick || dGuard < 0.055f || dGrip < 0.048f || dPommel < 0.085f)
					{
						alpha = 1.0f;
					}
					else if (dBlade < bladeThick + 0.08f)
					{
						alpha = 0.25f * (1.0f - (dBlade - bladeThick) / 0.08f);
					}
				}
				else if (key == "Shield")
				{
					// Heater shield outline + central boss
					const float maxX = (v < 0.0f) ? 0.48f : (0.48f * std::max(0.0f, 1.0f - v * 1.15f));
					const bool inside = (v > -0.58f && v < 0.72f && std::abs(u) < maxX);
					const bool innerCut = (v > -0.45f && v < 0.54f && std::abs(u) < maxX - 0.10f);
					const float dBoss = std::sqrt(u * u + (v + 0.04f) * (v + 0.04f));
					if ((inside && !innerCut) || dBoss < 0.14f) alpha = 0.95f;
					else if (innerCut) alpha = 0.22f;
				}
				else if (key == "Fist")
				{
					// Compact gauntlet fist silhouette
					const bool palm = (std::abs(u) < 0.30f && v > -0.15f && v < 0.40f);
					const bool wrist = (std::abs(u) < 0.20f && v >= 0.35f && v < 0.62f);
					const float dKnuckle = std::abs(v + 0.18f);
					if (palm || wrist || (std::abs(u) < 0.32f && dKnuckle < 0.10f)) alpha = 0.88f;
				}
				else if (key == "FlaskHP" || key == "FlaskMP")
				{
					// Ornate Souls-like corked glass flask with neck collar and bellied body
					const float dBelly = std::sqrt((u * 1.15f) * (u * 1.15f) + ((v - 0.16f) * 1.05f) * ((v - 0.16f) * 1.05f));
					const bool neck = (std::abs(u) < 0.15f && v < -0.18f && v > -0.54f);
					const bool rim = (std::abs(u) < 0.24f && v >= -0.56f && v <= -0.46f);
					const bool cork = (std::abs(u) < 0.10f && v < -0.54f && v > -0.72f);
					if (dBelly < 0.44f || neck || rim || cork)
					{
						const bool liquid = (v > 0.04f && dBelly < 0.36f);
						alpha = liquid ? 1.0f : ((dBelly > 0.35f && dBelly < 0.44f) || rim || cork || neck ? 0.78f : 0.30f);
					}
					else if (dBelly < 0.56f)
					{
						alpha = 0.22f * (1.0f - (dBelly - 0.44f) / 0.12f);
					}
				}
				else if (key == "Bolt")
				{
					const float dMain = DistToSegment(u, v, -0.02f, -0.68f, -0.02f, 0.65f);
					const float dWingL = DistToSegment(u, v, -0.02f, -0.52f, -0.28f, -0.10f);
					const float dWingR = DistToSegment(u, v, -0.02f, -0.52f, 0.24f, -0.10f);
					const float dMin = std::min({ dMain, dWingL, dWingR });
					if (dMin < 0.085f) alpha = 1.0f;
					else if (r < 0.72f) alpha = 0.20f * (1.0f - r / 0.72f);
				}
				else if (key == "Fan")
				{
					const float d1 = DistToSegment(u, v, 0.0f, 0.52f, -0.48f, -0.42f);
					const float d2 = DistToSegment(u, v, 0.0f, 0.52f, 0.0f, -0.58f);
					const float d3 = DistToSegment(u, v, 0.0f, 0.52f, 0.48f, -0.42f);
					const float dMin = std::min({ d1, d2, d3 });
					if (dMin < 0.075f) alpha = 1.0f;
					else if (dMin < 0.16f) alpha = 0.26f * (1.0f - (dMin - 0.075f) / 0.085f);
				}
				else if (key == "Barrier" || key == "Ward")
				{
					const float ring = std::abs(r - 0.52f);
					const float crossH = std::abs(v);
					const float crossV = std::abs(u);
					if (ring < 0.075f || (r < 0.52f && std::min(crossH, crossV) < 0.055f)) alpha = 0.95f;
					else if (r < 0.68f) alpha = 0.20f * (1.0f - r / 0.68f);
				}
				else if (key == "Meteor")
				{
					const float dCore = std::sqrt((u + 0.12f) * (u + 0.12f) + (v - 0.22f) * (v - 0.22f));
					const float dTail1 = DistToSegment(u, v, -0.12f, 0.22f, 0.46f, -0.54f);
					const float dTail2 = DistToSegment(u, v, -0.22f, 0.12f, 0.28f, -0.48f);
					if (dCore < 0.24f || dTail1 < 0.08f || dTail2 < 0.06f) alpha = 1.0f;
					else if (dCore < 0.42f) alpha = 0.30f * (1.0f - (dCore - 0.24f) / 0.18f);
				}
				else
				{
					// Subtle empty diamond emblem for unassigned Elden Ring frames
					const float diamond = std::abs(u) + std::abs(v);
					if (std::abs(diamond - 0.42f) < 0.045f) alpha = 0.22f;
				}

				const uint8_t aByte = static_cast<uint8_t>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
				pixels[py * kSize + px] = (static_cast<uint32_t>(aByte) << 24) | 0x00FFFFFFu;
			}
		}

		D3D11_TEXTURE2D_DESC desc = {};
		desc.Width = kSize;
		desc.Height = kSize;
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_IMMUTABLE;
		desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

		D3D11_SUBRESOURCE_DATA initData = {};
		initData.pSysMem = pixels.data();
		initData.SysMemPitch = static_cast<UINT>(kSize * sizeof(uint32_t));

		Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
		if (FAILED(device->CreateTexture2D(&desc, &initData, tex.GetAddressOf()))) return nullptr;

		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
		if (FAILED(device->CreateShaderResourceView(tex.Get(), nullptr, srv.GetAddressOf()))) return nullptr;

		s_actionSlotCrestCache[key] = srv;
		return srv.Get();
	}

	ActionSlotHUDComponent::ActionSlotHUDComponent(Actor* owner)
		: IComponent(owner)
	{
		ApplyEldenRingCrossPreset();
	}

	void ActionSlotHUDComponent::ApplyEldenRingCrossPreset()
	{
		m_slots.clear();

		SlotBoxConfig topSpells;
		topSpells.id = "TopSpells";
		topSpells.channelKey = "Spells";
		topSpells.posX = 88.0f;
		topSpells.posY = 480.0f;
		topSpells.width = 54.0f;
		topSpells.height = 64.0f;
		topSpells.keyHint = "C";
		topSpells.emptyIconStyle = "Empty";
		m_slots.push_back(std::move(topSpells));

		SlotBoxConfig bottomItems;
		bottomItems.id = "BottomItems";
		bottomItems.channelKey = "Items";
		bottomItems.posX = 88.0f;
		bottomItems.posY = 616.0f;
		bottomItems.width = 54.0f;
		bottomItems.height = 64.0f;
		bottomItems.keyHint = "V/R";
		bottomItems.emptyIconStyle = "Empty";
		m_slots.push_back(std::move(bottomItems));

		SlotBoxConfig leftHand;
		leftHand.id = "LeftHand";
		leftHand.channelKey = "LeftHand";
		leftHand.posX = 28.0f;
		leftHand.posY = 548.0f;
		leftHand.width = 54.0f;
		leftHand.height = 64.0f;
		leftHand.keyHint = "Z";
		leftHand.emptyIconStyle = "Shield";
		m_slots.push_back(std::move(leftHand));

		SlotBoxConfig rightHand;
		rightHand.id = "RightHand";
		rightHand.channelKey = "RightHand";
		rightHand.posX = 148.0f;
		rightHand.posY = 548.0f;
		rightHand.width = 54.0f;
		rightHand.height = 64.0f;
		rightHand.keyHint = "X";
		rightHand.emptyIconStyle = "Sword";
		m_slots.push_back(std::move(rightHand));
	}

	void ActionSlotHUDComponent::ApplyHorizontalBarPreset(const std::string& channelKey, int count)
	{
		m_slots.clear();
		const int safeCount = std::clamp(count, 1, 8);
		for (int i = 0; i < safeCount; ++i)
		{
			SlotBoxConfig box;
			box.id = channelKey + "_" + std::to_string(i + 1);
			box.channelKey = channelKey;
			box.showFixedIndex = true;
			box.fixedIndex = i;
			box.posX = 36.0f + static_cast<float>(i) * 62.0f;
			box.posY = 604.0f;
			box.width = 54.0f;
			box.height = 64.0f;
			box.keyHint = std::to_string(i + 1);
			m_slots.push_back(std::move(box));
		}
	}

	void ActionSlotHUDComponent::ApplyGrid2x2Preset(const std::string& channelKey)
	{
		m_slots.clear();
		for (int i = 0; i < 4; ++i)
		{
			const int col = i % 2;
			const int row = i / 2;
			SlotBoxConfig box;
			box.id = channelKey + "_" + std::to_string(i + 1);
			box.channelKey = channelKey;
			box.showFixedIndex = true;
			box.fixedIndex = i;
			box.posX = 36.0f + static_cast<float>(col) * 62.0f;
			box.posY = 532.0f + static_cast<float>(row) * 72.0f;
			box.width = 54.0f;
			box.height = 64.0f;
			box.keyHint = std::to_string(i + 1);
			m_slots.push_back(std::move(box));
		}
	}

	void ActionSlotHUDComponent::Start()
	{
		UIButtonComponent::RefreshDiscoveredFonts();
	}

	bool ActionSlotHUDComponent::ResolveDisplayEntry(const SlotBoxConfig& box, LoadoutEntry& outEntry, float& outAlertTimer) const
	{
		outAlertTimer = 0.0f;
		if (!m_owner) return false;

		if (const auto* loadout = m_owner->GetComponent<EquipmentLoadoutComponent>())
		{
			outAlertTimer = loadout->GetAlertFlashTimer(box.channelKey);
			if (const LoadoutChannel* ch = loadout->FindChannel(box.channelKey))
			{
				if (ch->entries.empty()) return false;
				const int idx = box.showFixedIndex ? box.fixedIndex : ch->activeIndex;
				if (idx < 0 || idx >= static_cast<int>(ch->entries.size())) return false;
				outEntry = ch->entries[idx];
				return true;
			}
		}

		// Graceful fallback for actors using legacy CombatBlackBoard::spellLoadout directly
		if (box.channelKey == "Spells")
		{
			if (const auto* bb = m_owner->GetComponent<CombatBlackBoard>())
			{
				outAlertTimer = bb->insufficientManaFlashTimer;
				if (bb->spellLoadout.empty()) return false;
				const int idx = box.showFixedIndex ? box.fixedIndex : bb->activeSpellIndex;
				if (idx < 0 || idx >= static_cast<int>(bb->spellLoadout.size())) return false;
				const SpellSlotEntry& s = bb->spellLoadout[idx];
				outEntry.displayName = s.displayName;
				outEntry.iconStyle = s.iconStyle;
				outEntry.iconTexPath = s.iconTexPath;
				outEntry.keybindLabel = s.keybindLabel;
				outEntry.manaCost = s.manaCost;
				outEntry.cooldownDuration = s.cooldownDuration;
				outEntry.cooldownRemaining = s.cooldownRemaining;
				outEntry.accentColor = s.accentColor;
				return true;
			}
		}
		return false;
	}

	void ActionSlotHUDComponent::DrawSlotCard(
		GameContext& gameContext,
		ID3D11Device* device,
		const SlotBoxConfig& box,
		int slotIdx,
		float scaleX,
		float scaleY,
		float /*vpX*/,
		float /*vpY*/
	)
	{
		LoadoutEntry entry;
		float alertTimer = 0.0f;
		const bool hasEntry = ResolveDisplayEntry(box, entry, alertTimer);
		if (!hasEntry && box.hideWhenEmpty) return;

		ID3D11ShaderResourceView* whiteTex = GetOrCreateWhiteTexture(device);
		if (!whiteTex) return;

		const float x = box.posX * scaleX;
		const float y = box.posY * scaleY;
		const float w = std::max(8.0f, box.width * scaleX);
		const float h = std::max(8.0f, box.height * scaleY);

		RECT fullRect = {
			static_cast<LONG>(x),
			static_cast<LONG>(y),
			static_cast<LONG>(x + w),
			static_cast<LONG>(y + h)
		};

		// Dark recessed card backdrop (optionally textured)
		ID3D11ShaderResourceView* bgSrv = whiteTex;
		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> customBg;
		if (!box.bgTexPath.empty())
		{
			if (TryLoadCachedTextureFile(device, StringUtils::ToWString(box.bgTexPath), customBg.GetAddressOf()) && customBg)
			{
				bgSrv = customBg.Get();
			}
		}
		DirectX::SimpleMath::Vector4 bgTint = m_bgColor;
		if (!hasEntry) bgTint.w *= 0.72f;
		m_spriteBatch->Draw(bgSrv, fullRect, nullptr, bgTint);

		// Subtle inner glow tinted by the active item's accent color
		if (hasEntry)
		{
			const float pad = std::max(1.0f, m_slotPadding * std::min(scaleX, scaleY));
			RECT glowRect = {
				static_cast<LONG>(x + pad),
				static_cast<LONG>(y + pad),
				static_cast<LONG>(x + w - pad),
				static_cast<LONG>(y + h - pad)
			};
			DirectX::SimpleMath::Vector4 glow = entry.accentColor;
			glow.w = 0.14f;
			m_spriteBatch->Draw(whiteTex, glowRect, nullptr, glow);

			// Custom icon texture or procedural crest bitmap
			Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> customIcon;
			ID3D11ShaderResourceView* iconSrv = nullptr;
			if (!entry.iconTexPath.empty())
			{
				if (TryLoadCachedTextureFile(device, StringUtils::ToWString(entry.iconTexPath), customIcon.GetAddressOf()) && customIcon)
				{
					iconSrv = customIcon.Get();
				}
			}
			if (!iconSrv)
			{
				iconSrv = GetOrCreateProceduralCrest(device, entry.iconStyle);
			}
			if (iconSrv)
			{
				const float iconInset = pad + 4.0f * std::min(scaleX, scaleY);
				const float availW = std::max(4.0f, w - iconInset * 2.0f);
				const float availH = std::max(4.0f, h - iconInset * 2.0f);
				const float side = std::min(availW, availH);
				const float ix = x + (w - side) * 0.5f;
				const float iy = y + (h - side) * 0.5f;
				RECT iconRect = {
					static_cast<LONG>(ix),
					static_cast<LONG>(iy),
					static_cast<LONG>(ix + side),
					static_cast<LONG>(iy + side)
				};
				DirectX::SimpleMath::Vector4 iconTint = entry.iconTexPath.empty() ? entry.accentColor : DirectX::SimpleMath::Vector4(1.0f, 1.0f, 1.0f, 1.0f);
				if (entry.maxCharges > 0 && entry.currentCharges <= 0)
				{
					iconTint.x *= 0.35f;
					iconTint.y *= 0.35f;
					iconTint.z *= 0.35f;
					iconTint.w *= 0.65f;
				}
				m_spriteBatch->Draw(iconSrv, iconRect, nullptr, iconTint);
			}

			// Dark radial/vertical cooldown wipe overlay
			if (entry.cooldownDuration > 0.001f && entry.cooldownRemaining > 0.001f)
			{
				const float cdFrac = std::clamp(entry.cooldownRemaining / entry.cooldownDuration, 0.0f, 1.0f);
				const LONG topCut = static_cast<LONG>(y + h * (1.0f - cdFrac));
				RECT cdRect = { fullRect.left, topCut, fullRect.right, fullRect.bottom };
				m_spriteBatch->Draw(whiteTex, cdRect, nullptr, DirectX::SimpleMath::Vector4(0.02f, 0.02f, 0.03f, 0.68f));
			}
		}
		else if (!box.emptyIconStyle.empty())
		{
			if (ID3D11ShaderResourceView* ghostCrest = GetOrCreateProceduralCrest(device, box.emptyIconStyle))
			{
				const float side = std::min(w, h) * 0.52f;
				RECT ghostRect = {
					static_cast<LONG>(x + (w - side) * 0.5f),
					static_cast<LONG>(y + (h - side) * 0.5f),
					static_cast<LONG>(x + (w + side) * 0.5f),
					static_cast<LONG>(y + (h + side) * 0.5f)
				};
				m_spriteBatch->Draw(ghostCrest, ghostRect, nullptr, DirectX::SimpleMath::Vector4(0.45f, 0.40f, 0.30f, 0.24f));
			}
		}

		// Frame border: highlight active cards, alert flash in red, or show gizmo selection in cyan
		bool isSelectedInChannel = hasEntry;
		if (const auto* loadout = m_owner->GetComponent<EquipmentLoadoutComponent>())
		{
			if (const LoadoutChannel* ch = loadout->FindChannel(box.channelKey))
			{
				isSelectedInChannel = !box.showFixedIndex || (box.fixedIndex == ch->activeIndex);
			}
		}

		DirectX::SimpleMath::Vector4 borderCol = (hasEntry && isSelectedInChannel) ? m_highlightColor : m_borderColor;
		if (alertTimer > 0.0f)
		{
			borderCol = DirectX::SimpleMath::Vector4(0.95f, 0.22f, 0.18f, 1.0f);
		}
#if HEIN_WITH_EDITOR
		if (gameContext.isEditorMode && g_ActiveGizmoTarget == this && m_selectedSlotIndex == slotIdx)
		{
			borderCol = DirectX::SimpleMath::Vector4(0.15f, 0.92f, 1.0f, 1.0f);
		}
#else
		(void)gameContext;
		(void)slotIdx;
#endif

		const std::string& chosenFramePath = (hasEntry && isSelectedInChannel && !box.selectedFrameTexPath.empty())
			? box.selectedFrameTexPath
			: box.frameTexPath;
		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> frameSrv;
		if (!chosenFramePath.empty() &&
			TryLoadCachedTextureFile(device, StringUtils::ToWString(chosenFramePath), frameSrv.GetAddressOf()) &&
			frameSrv)
		{
			m_spriteBatch->Draw(frameSrv.Get(), fullRect, nullptr, borderCol);
		}
		else
		{
			const float b = std::max(1.0f, m_borderThickness * std::min(scaleX, scaleY));
			const LONG bL = static_cast<LONG>(b);
			RECT topB = { fullRect.left, fullRect.top, fullRect.right, fullRect.top + bL };
			RECT botB = { fullRect.left, fullRect.bottom - bL, fullRect.right, fullRect.bottom };
			RECT leftB = { fullRect.left, fullRect.top, fullRect.left + bL, fullRect.bottom };
			RECT rightB = { fullRect.right - bL, fullRect.top, fullRect.right, fullRect.bottom };
			m_spriteBatch->Draw(whiteTex, topB, nullptr, borderCol);
			m_spriteBatch->Draw(whiteTex, botB, nullptr, borderCol);
			m_spriteBatch->Draw(whiteTex, leftB, nullptr, borderCol);
			m_spriteBatch->Draw(whiteTex, rightB, nullptr, borderCol);
		}

		// Badge text: flask charges / mana cost / key hint / optional title
		if (m_font)
		{
			const float baseScale = std::min(scaleX, scaleY) * m_fontScale;
			const float hintScale = baseScale * 0.28f;
			const float badgeScale = baseScale * 0.36f;
			const DirectX::SimpleMath::Vector4 shadowCol(0.0f, 0.0f, 0.0f, 0.9f);

			if (m_showKeyHints && !box.keyHint.empty())
			{
				const std::wstring wHint = StringUtils::ToWString(box.keyHint);
				const DirectX::SimpleMath::Vector2 hintPos(x + 4.0f * scaleX, y + 3.0f * scaleY);
				m_font->DrawString(m_spriteBatch.get(), wHint.c_str(), DirectX::SimpleMath::Vector2(hintPos.x + 1.0f, hintPos.y + 1.0f), shadowCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, hintScale);
				m_font->DrawString(m_spriteBatch.get(), wHint.c_str(), hintPos, m_hintColor, 0.0f, DirectX::SimpleMath::Vector2::Zero, hintScale);
			}

			if (hasEntry)
			{
				wchar_t badge[32] = L"";
				if (entry.maxCharges > 0)
				{
					swprintf_s(badge, L"%d", entry.currentCharges);
				}
				else if (entry.manaCost > 0.0f)
				{
					swprintf_s(badge, L"%.0f", entry.manaCost);
				}
				if (badge[0] != L'\0')
				{
					const DirectX::SimpleMath::Vector2 m = m_font->MeasureString(badge);
					const DirectX::SimpleMath::Vector2 bPos(x + w - m.x * badgeScale - 5.0f * scaleX, y + h - m.y * badgeScale - 4.0f * scaleY);
					m_font->DrawString(m_spriteBatch.get(), badge, DirectX::SimpleMath::Vector2(bPos.x + 1.0f, bPos.y + 1.0f), shadowCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, badgeScale);
					m_font->DrawString(m_spriteBatch.get(), badge, bPos, m_titleColor, 0.0f, DirectX::SimpleMath::Vector2::Zero, badgeScale);
				}

				if (m_showActiveTitle && !entry.displayName.empty())
				{
					const std::wstring wTitle = StringUtils::ToWString(entry.displayName);
					const DirectX::SimpleMath::Vector2 tPos(x, y + h + 2.0f * scaleY);
					m_font->DrawString(m_spriteBatch.get(), wTitle.c_str(), DirectX::SimpleMath::Vector2(tPos.x + 1.0f, tPos.y + 1.0f), shadowCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, hintScale * 0.95f);
					m_font->DrawString(m_spriteBatch.get(), wTitle.c_str(), tPos, m_titleColor, 0.0f, DirectX::SimpleMath::Vector2::Zero, hintScale * 0.95f);
				}
			}
		}
	}

	void ActionSlotHUDComponent::Draw2D(GameContext& gameContext)
	{
		if (!m_isVisible || m_slots.empty() || !gameContext.showUI || gameContext.isSceneViewPass) return;

		const bool isEditingThis =
#if HEIN_WITH_EDITOR
			(gameContext.isEditorMode && HEIN::g_ActiveGizmoTarget == this);
#else
			false;
#endif
		if (!isEditingThis && !ShouldRenderActorHUD(m_owner, m_visibilityMode, gameContext))
		{
			return;
		}

		ID3D11DeviceContext* context = gameContext.deviceResources.GetD3DDeviceContext();
		ID3D11Device* device = gameContext.deviceResources.GetD3DDevice();
		if (!context || !device) return;

		if (!m_spriteBatch || m_cachedDevice != device)
		{
			m_cachedDevice = device;
			m_spriteBatch = std::make_unique<DirectX::SpriteBatch>(context);
			m_font.reset();
		}
		if (!m_font && !m_spriteFontPath.empty())
		{
			m_font = UIButtonComponent::GetOrCreateFont(device, StringUtils::ToWString(m_spriteFontPath));
		}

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

		m_spriteBatch->Begin(DirectX::SpriteSortMode_Deferred, gameContext.commonStates.NonPremultiplied());
		for (int i = 0; i < static_cast<int>(m_slots.size()); ++i)
		{
			if (!m_slots[i].visible) continue;
			DrawSlotCard(gameContext, device, m_slots[i], i, scaleX, scaleY, vp.TopLeftX, vp.TopLeftY);
		}
		m_spriteBatch->End();
	}

	bool ActionSlotHUDComponent::HitTest2D(float refX, float refY)
	{
		if (!m_isVisible) return false;
		for (int i = static_cast<int>(m_slots.size()) - 1; i >= 0; --i)
		{
			const SlotBoxConfig& s = m_slots[i];
			if (!s.visible) continue;
			if (refX >= s.posX && refX <= s.posX + s.width && refY >= s.posY && refY <= s.posY + s.height)
			{
				m_selectedSlotIndex = i;
				return true;
			}
		}
		return false;
	}

#if HEIN_WITH_EDITOR
	void ActionSlotHUDComponent::DrawGizmo(
		const DirectX::SimpleMath::Matrix& /*view*/,
		const DirectX::SimpleMath::Matrix& /*proj*/,
		int operation,
		int mode
	)
	{
		if (m_slots.empty()) return;
		if (m_selectedSlotIndex >= static_cast<int>(m_slots.size()))
		{
			m_selectedSlotIndex = -1;
		}

		ImGuizmo::SetOrthographic(true);
		float vpX = 0.0f, vpY = 0.0f, displayW = kRefWidth, displayH = kRefHeight;
		DebugUIManager::GetActiveViewportRect(vpX, vpY, displayW, displayH);

		const float scaleX = std::max(0.001f, displayW / kRefWidth);
		const float scaleY = std::max(0.001f, displayH / kRefHeight);

		ImDrawList* drawList = ImGui::GetWindowDrawList();
		ImGuizmo::SetDrawlist(drawList);
		ImGuizmo::SetRect(vpX, vpY, displayW, displayH);
		ImGuizmo::SetGizmoSizeClipSpace(0.12f);

		DirectX::SimpleMath::Matrix orthoView = DirectX::SimpleMath::Matrix::Identity;
		DirectX::SimpleMath::Matrix orthoProj = DirectX::SimpleMath::Matrix::CreateOrthographicOffCenter(
			vpX, vpX + displayW, vpY + displayH, vpY, -1000.0f, 1000.0f
		);

		float minX = 99999.0f, minY = 99999.0f, maxX = -99999.0f, maxY = -99999.0f;
		if (m_selectedSlotIndex >= 0)
		{
			const SlotBoxConfig& sel = m_slots[m_selectedSlotIndex];
			minX = vpX + sel.posX * scaleX;
			minY = vpY + sel.posY * scaleY;
			maxX = minX + sel.width * scaleX;
			maxY = minY + sel.height * scaleY;
		}
		else
		{
			for (const auto& s : m_slots)
			{
				const float sx = vpX + s.posX * scaleX;
				const float sy = vpY + s.posY * scaleY;
				minX = std::min(minX, sx);
				minY = std::min(minY, sy);
				maxX = std::max(maxX, sx + s.width * scaleX);
				maxY = std::max(maxY, sy + s.height * scaleY);
			}
		}

		const float prevMinRefX = (minX - vpX) / scaleX;
		const float prevMinRefY = (minY - vpY) / scaleY;
		DirectX::SimpleMath::Vector3 centerPos((minX + maxX) * 0.5f, (minY + maxY) * 0.5f, 0.0f);
		DirectX::SimpleMath::Vector3 scale(std::max(8.0f, maxX - minX), std::max(8.0f, maxY - minY), 1.0f);
		DirectX::SimpleMath::Matrix worldMat =
			DirectX::SimpleMath::Matrix::CreateScale(scale) *
			DirectX::SimpleMath::Matrix::CreateTranslation(centerPos);

		ImGuizmo::Manipulate(
			(float*)&orthoView.m[0][0],
			(float*)&orthoProj.m[0][0],
			static_cast<ImGuizmo::OPERATION>(operation),
			static_cast<ImGuizmo::MODE>(mode),
			(float*)&worldMat.m[0][0]
		);

		if (ImGuizmo::IsUsing())
		{
			DirectX::SimpleMath::Vector3 newScale, newPos;
			DirectX::SimpleMath::Quaternion newRot;
			if (worldMat.Decompose(newScale, newRot, newPos))
			{
				const float newW = std::max(16.0f, std::abs(newScale.x));
				const float newH = std::max(16.0f, std::abs(newScale.y));
				const float newMinRefX = ((newPos.x - vpX) - newW * 0.5f) / scaleX;
				const float newMinRefY = ((newPos.y - vpY) - newH * 0.5f) / scaleY;

				if (m_selectedSlotIndex >= 0)
				{
					SlotBoxConfig& sel = m_slots[m_selectedSlotIndex];
					sel.posX = newMinRefX;
					sel.posY = newMinRefY;
					sel.width = std::max(16.0f, newW / scaleX);
					sel.height = std::max(16.0f, newH / scaleY);
				}
				else
				{
					// Move the entire cross/cluster cleanly while keeping relative spacing intact
					const float dx = newMinRefX - prevMinRefX;
					const float dy = newMinRefY - prevMinRefY;
					for (auto& s : m_slots)
					{
						s.posX += dx;
						s.posY += dy;
					}
				}
			}
		}

		// Draw sibling and selected outlines inside Game View
		for (int i = 0; i < static_cast<int>(m_slots.size()); ++i)
		{
			if (i == m_selectedSlotIndex) continue;
			const auto& s = m_slots[i];
			const float sx = vpX + s.posX * scaleX;
			const float sy = vpY + s.posY * scaleY;
			drawList->AddRect(ImVec2(sx, sy), ImVec2(sx + s.width * scaleX, sy + s.height * scaleY), IM_COL32(255, 220, 120, 120), 0.0f, 0, 1.0f);
		}
		const ImU32 borderColor = (m_selectedSlotIndex >= 0) ? IM_COL32(0, 240, 255, 255) : IM_COL32(255, 180, 50, 255);
		drawList->AddRect(ImVec2(minX, minY), ImVec2(maxX, maxY), borderColor, 0.0f, 0, 2.0f);
	}
#else
	void ActionSlotHUDComponent::DrawGizmo(const DirectX::SimpleMath::Matrix&, const DirectX::SimpleMath::Matrix&, int, int) {}
#endif

	nlohmann::json ActionSlotHUDComponent::Serialize()
	{
		nlohmann::json data = IComponent::Serialize();
		data["IsVisible"] = m_isVisible;
		data["VisibilityMode"] = static_cast<int>(m_visibilityMode);
		data["ShowKeyHints"] = m_showKeyHints;
		data["ShowActiveTitle"] = m_showActiveTitle;
		data["SpriteFontPath"] = m_spriteFontPath;
		data["BorderThickness"] = m_borderThickness;
		data["SlotPadding"] = m_slotPadding;
		data["FontScale"] = m_fontScale;
		data["BgColor"] = { m_bgColor.x, m_bgColor.y, m_bgColor.z, m_bgColor.w };
		data["BorderColor"] = { m_borderColor.x, m_borderColor.y, m_borderColor.z, m_borderColor.w };
		data["HighlightColor"] = { m_highlightColor.x, m_highlightColor.y, m_highlightColor.z, m_highlightColor.w };
		data["TitleColor"] = { m_titleColor.x, m_titleColor.y, m_titleColor.z, m_titleColor.w };
		data["HintColor"] = { m_hintColor.x, m_hintColor.y, m_hintColor.z, m_hintColor.w };

		nlohmann::json slotsArr = nlohmann::json::array();
		for (const auto& s : m_slots)
		{
			nlohmann::json sj;
			sj["Id"] = s.id;
			sj["ChannelKey"] = s.channelKey;
			sj["ShowFixedIndex"] = s.showFixedIndex;
			sj["FixedIndex"] = s.fixedIndex;
			sj["PosX"] = s.posX;
			sj["PosY"] = s.posY;
			sj["Width"] = s.width;
			sj["Height"] = s.height;
			sj["Visible"] = s.visible;
			sj["HideWhenEmpty"] = s.hideWhenEmpty;
			sj["KeyHint"] = s.keyHint;
			sj["EmptyIconStyle"] = s.emptyIconStyle;
			sj["BgTexPath"] = s.bgTexPath;
			sj["FrameTexPath"] = s.frameTexPath;
			sj["SelectedFrameTexPath"] = s.selectedFrameTexPath;
			slotsArr.push_back(sj);
		}
		data["Slots"] = slotsArr;
		return data;
	}

	static void ReadColor4(const nlohmann::json& j, const char* key, DirectX::SimpleMath::Vector4& outColor)
	{
		if (j.contains(key) && j[key].is_array() && j[key].size() >= 4)
		{
			outColor = DirectX::SimpleMath::Vector4(
				j[key][0].get<float>(),
				j[key][1].get<float>(),
				j[key][2].get<float>(),
				j[key][3].get<float>()
			);
		}
	}

	void ActionSlotHUDComponent::Deserialize(const nlohmann::json& data)
	{
		IComponent::Deserialize(data);
		m_isVisible = data.value("IsVisible", true);
		m_visibilityMode = static_cast<HudVisibilityMode>(std::clamp(data.value("VisibilityMode", static_cast<int>(HudVisibilityMode::ActiveViewerOnly)), 0, 2));
		m_showKeyHints = data.value("ShowKeyHints", data.value("ShowSlotKeys", true));
		m_showActiveTitle = data.value("ShowActiveTitle", false);
		m_spriteFontPath = data.value("SpriteFontPath", std::string("Resources/Font/Cinzel-Bold.spritefont"));
		m_borderThickness = std::max(1.0f, data.value("BorderThickness", 2.0f));
		m_slotPadding = std::max(0.0f, data.value("SlotPadding", 5.0f));
		m_fontScale = std::clamp(data.value("FontScale", 1.0f), 0.3f, 3.0f);

		ReadColor4(data, "BgColor", m_bgColor);
		ReadColor4(data, "BorderColor", m_borderColor);
		ReadColor4(data, "HighlightColor", m_highlightColor);
		ReadColor4(data, "TitleColor", m_titleColor);
		ReadColor4(data, "HintColor", m_hintColor);
		ReadColor4(data, "SlotBgColor", m_bgColor);
		ReadColor4(data, "UnselectedBorderColor", m_borderColor);
		ReadColor4(data, "SelectedBorderColor", m_highlightColor);

		m_slots.clear();
		if (data.contains("Slots") && data["Slots"].is_array())
		{
			for (const auto& sj : data["Slots"])
			{
				SlotBoxConfig s;
				s.id = sj.value("Id", std::string("Slot"));
				s.channelKey = sj.value("ChannelKey", std::string("Spells"));
				s.showFixedIndex = sj.value("ShowFixedIndex", false);
				s.fixedIndex = sj.value("FixedIndex", 0);
				s.posX = sj.value("PosX", 88.0f);
				s.posY = sj.value("PosY", 480.0f);
				s.width = std::max(16.0f, sj.value("Width", 54.0f));
				s.height = std::max(16.0f, sj.value("Height", 64.0f));
				s.visible = sj.value("Visible", true);
				s.hideWhenEmpty = sj.value("HideWhenEmpty", false);
				s.keyHint = sj.value("KeyHint", std::string(""));
				s.emptyIconStyle = sj.value("EmptyIconStyle", std::string("Empty"));
				s.bgTexPath = sj.value("BgTexPath", std::string(""));
				s.frameTexPath = sj.value("FrameTexPath", std::string(""));
				s.selectedFrameTexPath = sj.value("SelectedFrameTexPath", std::string(""));
				m_slots.push_back(std::move(s));
			}
		}
		else if (data.contains("SlotGroupKey") || data.contains("SlotSize"))
		{
			// Graceful migration from legacy QuickSlotHUDComponent JSON scenes
			const std::string groupKey = data.value("SlotGroupKey", std::string("Spells"));
			const float px = data.value("PosX", 48.0f);
			const float py = data.value("PosY", 530.0f);
			const float sz = std::clamp(data.value("SlotSize", 64.0f), 20.0f, 160.0f);
			const float gap = data.value("SlotGap", 8.0f);
			const int layout = data.value("Layout", 0);
			if (layout == 2)
			{
				for (int i = 0; i < 4; ++i)
				{
					SlotBoxConfig s;
					s.id = groupKey + "_" + std::to_string(i + 1);
					s.channelKey = groupKey;
					s.showFixedIndex = true;
					s.fixedIndex = i;
					s.posX = px + static_cast<float>(i % 2) * (sz + gap);
					s.posY = py + static_cast<float>(i / 2) * (sz + gap);
					s.width = sz;
					s.height = sz;
					s.keyHint = std::to_string(i + 1);
					m_slots.push_back(std::move(s));
				}
			}
			else
			{
				ApplyEldenRingCrossPreset();
			}
		}
		else
		{
			ApplyEldenRingCrossPreset();
		}

		m_selectedSlotIndex = -1;
		m_font.reset();
	}

#if HEIN_WITH_EDITOR
	void ActionSlotHUDComponent::OnInspectorGUI(GameContext& /*gameContext*/)
	{
		if (!ImGui::CollapsingHeader("Action Slot HUD Component", ImGuiTreeNodeFlags_DefaultOpen)) return;

		bool isGizmoActive = (g_ActiveGizmoTarget == this);
		if (ImGui::RadioButton("Edit Slots with 2D Gizmo", isGizmoActive))
		{
			g_ActiveGizmoTarget = this;
		}
		ImGui::SameLine();
		if (m_selectedSlotIndex >= 0 && ImGui::SmallButton("Select Whole Group"))
		{
			m_selectedSlotIndex = -1;
		}

		ImGui::Checkbox("Visible", &m_isVisible);
		int visMode = static_cast<int>(m_visibilityMode);
		const char* visLabels[] = { "Always", "Active Viewer Only", "Hidden" };
		if (ImGui::Combo("HUD Visibility", &visMode, visLabels, 3))
		{
			m_visibilityMode = static_cast<HudVisibilityMode>(visMode);
		}
		ImGui::Checkbox("Show Key Hints", &m_showKeyHints);
		ImGui::Checkbox("Show Active Title", &m_showActiveTitle);

		if (ImGui::SmallButton("Preset: 4-Way Cross")) ApplyEldenRingCrossPreset();
		ImGui::SameLine();
		if (ImGui::SmallButton("Preset: Bar (4)")) ApplyHorizontalBarPreset("Spells", 4);
		ImGui::SameLine();
		if (ImGui::SmallButton("Preset: 2x2 Grid")) ApplyGrid2x2Preset("Spells");

		const auto& fonts = UIButtonComponent::GetDiscoveredFontPaths();
		if (ImGui::BeginCombo("SpriteFont", m_spriteFontPath.c_str()))
		{
			for (const auto& wPath : fonts)
			{
				const std::string nPath = StringUtils::ToString(wPath);
				if (ImGui::Selectable(nPath.c_str(), nPath == m_spriteFontPath))
				{
					m_spriteFontPath = nPath;
					m_font.reset();
				}
			}
			ImGui::EndCombo();
		}

		ImGui::DragFloat("Border Thickness", &m_borderThickness, 0.25f, 1.0f, 10.0f);
		ImGui::DragFloat("Padding", &m_slotPadding, 0.25f, 0.0f, 24.0f);
		ImGui::DragFloat("Font Scale", &m_fontScale, 0.05f, 0.4f, 2.5f);
		ImGui::ColorEdit4("Bg Color", &m_bgColor.x);
		ImGui::ColorEdit4("Border Color", &m_borderColor.x);
		ImGui::ColorEdit4("Highlight Color", &m_highlightColor.x);

		if (ImGui::SmallButton("+ Add Slot"))
		{
			SlotBoxConfig added;
			added.id = "CustomSlot_" + std::to_string(m_slots.size() + 1);
			added.posX = 240.0f;
			added.posY = 548.0f;
			m_slots.push_back(std::move(added));
			m_selectedSlotIndex = static_cast<int>(m_slots.size()) - 1;
		}

		int deleteIdx = -1;
		for (int i = 0; i < static_cast<int>(m_slots.size()); ++i)
		{
			SlotBoxConfig& s = m_slots[i];
			ImGui::PushID(i);
			char label[96];
			sprintf_s(label, "[%d] %s (%s)", i, s.id.c_str(), s.channelKey.c_str());
			const bool open = ImGui::TreeNodeEx(label, (m_selectedSlotIndex == i) ? ImGuiTreeNodeFlags_DefaultOpen : 0);
			if (open)
			{
				if (ImGui::SmallButton("Select Gizmo Box"))
				{
					m_selectedSlotIndex = i;
					g_ActiveGizmoTarget = this;
				}
				char buf[128];
				auto EditField = [&](const char* fldLabel, std::string& val)
				{
					sprintf_s(buf, "%s", val.c_str());
					if (ImGui::InputText(fldLabel, buf, sizeof(buf))) val = buf;
				};
				EditField("Id", s.id);
				EditField("Channel Key", s.channelKey);
				ImGui::Checkbox("Show Fixed Index", &s.showFixedIndex);
				if (s.showFixedIndex) ImGui::InputInt("Fixed Index", &s.fixedIndex);
				ImGui::DragFloat2("Position (1280x720)", &s.posX, 1.0f);
				ImGui::DragFloat2("Size", &s.width, 1.0f, 16.0f, 400.0f);
				ImGui::Checkbox("Visible", &s.visible);
				ImGui::Checkbox("Hide When Empty", &s.hideWhenEmpty);
				EditField("Key Hint", s.keyHint);
				EditField("Empty Icon Style", s.emptyIconStyle);
				EditField("Bg Texture", s.bgTexPath);
				EditField("Frame Texture", s.frameTexPath);
				EditField("Selected Frame Tex", s.selectedFrameTexPath);
				if (ImGui::SmallButton("Delete Slot")) deleteIdx = i;
				ImGui::TreePop();
			}
			ImGui::PopID();
		}
		if (deleteIdx >= 0)
		{
			m_slots.erase(m_slots.begin() + deleteIdx);
			m_selectedSlotIndex = -1;
		}
	}
#else
	void ActionSlotHUDComponent::OnInspectorGUI(GameContext& /*gameContext*/) {}
#endif
}
