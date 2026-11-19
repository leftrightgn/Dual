#include "pch.h"
#include "Components/SpellSlotHUDComponent.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "../../External/Engine/Entities/Actor.h"
#include "../../External/Engine/Framework/Game.h"
#include "../../External/Engine/Framework/GameContext.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <wrl/client.h>

namespace HEIN
{
	namespace
	{
		float DistToSegment(float px, float py, float ax, float ay, float bx, float by)
		{
			const float abx = bx - ax;
			const float aby = by - ay;
			const float apx = px - ax;
			const float apy = py - ay;
			const float lenSq = abx * abx + aby * aby;
			const float t = (lenSq > 1e-6f) ? std::clamp((apx * abx + apy * aby) / lenSq, 0.0f, 1.0f) : 0.0f;
			const float dx = px - (ax + abx * t);
			const float dy = py - (ay + aby * t);
			return std::sqrt(dx * dx + dy * dy);
		}

		float DistToHexBorder(float px, float py, float cx, float cy, float r)
		{
			const float qx = std::abs(px - cx);
			const float qy = std::abs(py - cy);
			const float apothem = r * 0.8660254f;
			const float d = std::max(qx, qx * 0.5f + qy * 0.8660254f) - apothem;
			return std::abs(d);
		}

		void AccumulateGlow(float& intensity, float dist, float coreWidth, float haloWidth, float strength)
		{
			if (dist < coreWidth)
			{
				intensity = std::max(intensity, strength);
			}
			else if (dist < coreWidth + haloWidth)
			{
				const float k = 1.0f - (dist - coreWidth) / haloWidth;
				intensity = std::max(intensity, strength * k * k);
			}
		}

		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> CreateSolidWhiteSRV(ID3D11Device* device)
		{
			Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
			if (!device) return srv;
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
			D3D11_SUBRESOURCE_DATA initData = { &pixel, sizeof(uint32_t), 0 };
			Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
			if (SUCCEEDED(device->CreateTexture2D(&desc, &initData, &tex)))
			{
				device->CreateShaderResourceView(tex.Get(), nullptr, &srv);
			}
			return srv;
		}

		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> CreateProceduralCrestSRV(ID3D11Device* device, const std::string& style)
		{
			Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
			if (!device) return srv;
			constexpr int kSize = 128;
			std::vector<uint32_t> pixels(static_cast<size_t>(kSize * kSize), 0);

			for (int y = 0; y < kSize; ++y)
			{
				const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(kSize);
				for (int x = 0; x < kSize; ++x)
				{
					const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(kSize);
					const float dx = u - 0.5f;
					const float dy = v - 0.5f;
					const float rad = std::sqrt(dx * dx + dy * dy);

					float baseAlpha = std::clamp(1.0f - (rad / 0.48f), 0.0f, 1.0f);
					float medallion = 0.0f;
					if (rad < 0.46f)
					{
						medallion = 0.14f + 0.14f * baseAlpha;
					}
					const float outerRim = std::abs(rad - 0.43f);
					const float innerRim = std::abs(rad - 0.37f);
					AccumulateGlow(medallion, outerRim, 0.008f, 0.018f, 0.55f);
					AccumulateGlow(medallion, innerRim, 0.004f, 0.012f, 0.30f);

					float sigil = 0.0f;
					if (style == "Fan")
					{
						const float orbD = std::hypot(u - 0.25f, v - 0.68f);
						AccumulateGlow(sigil, orbD, 0.032f, 0.045f, 0.95f);
						const float angles[3] = { -0.82f, -0.45f, -0.08f };
						for (float ang : angles)
						{
							const float tx = 0.25f + std::cos(ang) * 0.52f;
							const float ty = 0.68f + std::sin(ang) * 0.52f;
							AccumulateGlow(sigil, DistToSegment(u, v, 0.25f, 0.68f, tx, ty), 0.012f, 0.028f, 0.92f);
							AccumulateGlow(sigil, std::hypot(u - tx, v - ty), 0.020f, 0.030f, 1.0f);
						}
					}
					else if (style == "Barrier")
					{
						AccumulateGlow(sigil, DistToHexBorder(u, v, 0.50f, 0.50f, 0.14f), 0.009f, 0.020f, 0.95f);
						const float hexDist = 0.242f;
						for (int k = 0; k < 6; ++k)
						{
							const float a = static_cast<float>(k) * 1.04719755f;
							const float hx = 0.50f + std::cos(a) * hexDist;
							const float hy = 0.50f + std::sin(a) * hexDist;
							AccumulateGlow(sigil, DistToHexBorder(u, v, hx, hy, 0.12f), 0.007f, 0.016f, 0.72f);
						}
						AccumulateGlow(sigil, std::abs(rad - 0.36f), 0.008f, 0.022f, 0.85f);
					}
					else if (style == "Fireball")
					{
						const float orbD = std::hypot(u - 0.48f, v - 0.52f);
						AccumulateGlow(sigil, orbD, 0.13f, 0.09f, 1.0f);
						AccumulateGlow(sigil, std::abs(orbD - 0.24f), 0.012f, 0.025f, 0.85f);
						AccumulateGlow(sigil, DistToSegment(u, v, 0.48f, 0.34f, 0.22f, 0.18f), 0.016f, 0.032f, 0.90f);
						AccumulateGlow(sigil, DistToSegment(u, v, 0.60f, 0.44f, 0.78f, 0.26f), 0.014f, 0.028f, 0.85f);
						AccumulateGlow(sigil, DistToSegment(u, v, 0.36f, 0.56f, 0.18f, 0.40f), 0.014f, 0.028f, 0.85f);
					}
					else if (style == "Meteor")
					{
						AccumulateGlow(sigil, DistToSegment(u, v, 0.78f, 0.20f, 0.34f, 0.64f), 0.026f, 0.055f, 0.95f);
						AccumulateGlow(sigil, DistToSegment(u, v, 0.82f, 0.32f, 0.42f, 0.70f), 0.010f, 0.028f, 0.75f);
						AccumulateGlow(sigil, DistToSegment(u, v, 0.66f, 0.16f, 0.28f, 0.56f), 0.010f, 0.028f, 0.75f);
						const float coreD = std::hypot(u - 0.33f, v - 0.66f);
						AccumulateGlow(sigil, coreD, 0.068f, 0.060f, 1.0f);
						AccumulateGlow(sigil, std::abs(std::hypot((u - 0.33f) * 0.75f, (v - 0.72f) * 1.6f) - 0.18f), 0.008f, 0.020f, 0.70f);
					}
					else
					{
						AccumulateGlow(sigil, DistToSegment(u, v, 0.24f, 0.76f, 0.76f, 0.24f), 0.016f, 0.036f, 0.96f);
						AccumulateGlow(sigil, std::abs(u - 0.68f) + std::abs(v - 0.32f), 0.06f, 0.045f, 0.85f);
						AccumulateGlow(sigil, DistToSegment(u, v, 0.56f, 0.24f, 0.80f, 0.24f), 0.006f, 0.016f, 0.75f);
						AccumulateGlow(sigil, DistToSegment(u, v, 0.68f, 0.12f, 0.68f, 0.36f), 0.006f, 0.016f, 0.75f);
					}

					const float finalVal = std::clamp(medallion * 0.45f + sigil, 0.0f, 1.0f);
					const float finalAlpha = (rad > 0.48f) ? 0.0f : std::clamp(0.45f * (1.0f - rad / 0.48f) + sigil * 0.95f, 0.0f, 1.0f);
					const uint8_t c = static_cast<uint8_t>(std::round(finalVal * 255.0f));
					const uint8_t a = static_cast<uint8_t>(std::round(finalAlpha * 255.0f));
					pixels[static_cast<size_t>(y * kSize + x)] =
						(static_cast<uint32_t>(a) << 24) |
						(static_cast<uint32_t>(c) << 16) |
						(static_cast<uint32_t>(c) << 8) |
						static_cast<uint32_t>(c);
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
			D3D11_SUBRESOURCE_DATA initData = { pixels.data(), static_cast<UINT>(kSize * sizeof(uint32_t)), 0 };
			Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
			if (SUCCEEDED(device->CreateTexture2D(&desc, &initData, &tex)))
			{
				device->CreateShaderResourceView(tex.Get(), nullptr, &srv);
			}
			return srv;
		}
	}

	struct SpellSlotHUDComponent::SpellHUDResources
	{
		std::unique_ptr<DirectX::SpriteBatch> spriteBatch;
		std::shared_ptr<DirectX::SpriteFont> font;
		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> whiteTex;
		std::unordered_map<std::string, Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> crestTextures;
		ID3D11Device* cachedDevice = nullptr;

		void Reset()
		{
			spriteBatch.reset();
			font.reset();
			whiteTex.Reset();
			crestTextures.clear();
			cachedDevice = nullptr;
		}
	};

	SpellSlotHUDComponent::SpellSlotHUDComponent(Actor* owner)
		: IComponent(owner)
	{
	}

	void SpellSlotHUDComponent::Start()
	{
		m_blackboard = m_owner ? m_owner->GetComponent<CombatBlackBoard>() : nullptr;
	}

	void SpellSlotHUDComponent::Draw2D(GameContext& gameContext)
	{
		if (!gameContext.showUI || gameContext.isSceneViewPass || !m_owner || !m_owner->IsActive() || m_owner->GetActorType() != ActorType::Player)
		{
			return;
		}

		if (!m_blackboard)
		{
			m_blackboard = m_owner->GetComponent<CombatBlackBoard>();
		}
		const CombatBlackBoard* bb = m_blackboard;
		if (!bb || bb->spellLoadout.empty())
		{
			return;
		}

		const SpellSlotEntry* active = bb->GetActiveSpell();
		if (!active)
		{
			return;
		}

		ID3D11Device* device = gameContext.deviceResources.GetD3DDevice();
		ID3D11DeviceContext* context = gameContext.deviceResources.GetD3DDeviceContext();
		if (!device || !context)
		{
			return;
		}

		D3D11_VIEWPORT vp = {};
		UINT numVp = 1;
		context->RSGetViewports(&numVp, &vp);
		if (vp.Width <= 0.0f || vp.Height <= 0.0f)
		{
			vp = (gameContext.gameViewport.Width > 0.0f && gameContext.gameViewport.Height > 0.0f)
				? gameContext.gameViewport
				: gameContext.deviceResources.GetScreenViewport();
		}
		if (vp.Width <= 0.0f || vp.Height <= 0.0f)
		{
			return;
		}

		if (!m_resources)
		{
			m_resources = std::make_shared<SpellHUDResources>();
			std::weak_ptr<SpellHUDResources> weakRes = m_resources;
			Game::RegisterDeviceCleanupCallback([weakRes]()
			{
				if (auto res = weakRes.lock())
				{
					res->Reset();
				}
			});
		}

		if (m_resources->cachedDevice != device)
		{
			m_resources->Reset();
			m_resources->cachedDevice = device;
			m_resources->spriteBatch = std::make_unique<DirectX::SpriteBatch>(context);
			if (::GetFileAttributesW(L"Resources/Font/Cinzel-Bold.spritefont") != INVALID_FILE_ATTRIBUTES)
			{
				try
				{
					m_resources->font = std::make_shared<DirectX::SpriteFont>(device, L"Resources/Font/Cinzel-Bold.spritefont");
				}
				catch (...)
				{
					m_resources->font.reset();
				}
			}
			m_resources->whiteTex = CreateSolidWhiteSRV(device);
			for (const char* styleName : { "Bolt", "Fan", "Barrier", "Fireball", "Meteor" })
			{
				m_resources->crestTextures[styleName] = CreateProceduralCrestSRV(device, styleName);
			}
		}

		if (!m_resources->spriteBatch || !m_resources->whiteTex)
		{
			return;
		}

		const float scaleX = vp.Width / 1280.0f;
		const float scaleY = vp.Height / 720.0f;
		const float uiScale = std::max(0.45f, std::min(scaleX, scaleY));

		const bool canAfford = bb->HasAvailableMana(active->manaCost);
		const bool isFlashingRed = (bb->insufficientManaFlashTimer > 0.0f);

		DirectX::SimpleMath::Vector4 frameColor(0.78f, 0.64f, 0.30f, 0.96f);
		if (isFlashingRed)
		{
			const float pulse = 0.65f + 0.35f * std::sin(bb->insufficientManaFlashTimer * 36.0f);
			frameColor = DirectX::SimpleMath::Vector4(1.0f, 0.24f, 0.20f, std::clamp(pulse, 0.55f, 1.0f));
		}
		else if (!canAfford)
		{
			frameColor = DirectX::SimpleMath::Vector4(0.45f, 0.45f, 0.48f, 0.88f);
		}

		const auto toRect = [](float x, float y, float w, float h) -> RECT
		{
			RECT r;
			r.left = static_cast<LONG>(std::round(x));
			r.top = static_cast<LONG>(std::round(y));
			r.right = static_cast<LONG>(std::round(x + w));
			r.bottom = static_cast<LONG>(std::round(y + h));
			return r;
		};

		const auto drawBox = [&](float x, float y, float w, float h, float borderPx,
			const DirectX::SimpleMath::Vector4& bgCol, const DirectX::SimpleMath::Vector4& borderCol)
		{
			ID3D11ShaderResourceView* white = m_resources->whiteTex.Get();
			m_resources->spriteBatch->Draw(white, toRect(x, y, w, h), nullptr, bgCol);
			const float b = std::max(1.0f, borderPx);
			m_resources->spriteBatch->Draw(white, toRect(x, y, w, b), nullptr, borderCol);
			m_resources->spriteBatch->Draw(white, toRect(x, y + h - b, w, b), nullptr, borderCol);
			m_resources->spriteBatch->Draw(white, toRect(x, y, b, h), nullptr, borderCol);
			m_resources->spriteBatch->Draw(white, toRect(x + w - b, y, b, h), nullptr, borderCol);
		};

		const auto getCrestSRV = [&](const std::string& style) -> ID3D11ShaderResourceView*
		{
			auto it = m_resources->crestTextures.find(style);
			if (it != m_resources->crestTextures.end() && it->second)
			{
				return it->second.Get();
			}
			auto defIt = m_resources->crestTextures.find("Bolt");
			return (defIt != m_resources->crestTextures.end()) ? defIt->second.Get() : nullptr;
		};

		const auto toWide = [](const std::string& s) -> std::wstring
		{
			if (s.empty()) return std::wstring();
			const int len = ::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
			if (len <= 0) return std::wstring();
			std::wstring ws(static_cast<size_t>(len), L'\0');
			::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, ws.data(), len);
			if (!ws.empty() && ws.back() == L'\0') ws.pop_back();
			return ws;
		};

		const float baseX = 48.0f * scaleX;
		const float baseY = 542.0f * scaleY;
		const float slotSize = 74.0f * uiScale;
		const float slotGap = 10.0f * uiScale;
		const float pad = 6.0f * uiScale;
		const float borderPx = std::max(1.5f, 2.2f * uiScale);
		const int activeIdx = std::clamp(bb->activeSpellIndex, 0, static_cast<int>(bb->spellLoadout.size()) - 1);

		context->OMSetDepthStencilState(gameContext.commonStates.DepthNone(), 0);
		m_resources->spriteBatch->Begin(DirectX::SpriteSortMode_Deferred, gameContext.commonStates.NonPremultiplied());

		const auto drawText = [&](const wchar_t* text, float x, float y, float fontScale, const DirectX::SimpleMath::Vector4& col)
		{
			if (!m_resources->font) return;
			const DirectX::SimpleMath::Vector4 shadowCol(0.0f, 0.0f, 0.0f, 0.90f);
			const float shadowOff = std::max(1.0f, 1.5f * uiScale);
			m_resources->font->DrawString(
				m_resources->spriteBatch.get(), text,
				DirectX::SimpleMath::Vector2(x + shadowOff, y + shadowOff),
				shadowCol, 0.0f, DirectX::SimpleMath::Vector2::Zero, fontScale);
			m_resources->font->DrawString(
				m_resources->spriteBatch.get(), text,
				DirectX::SimpleMath::Vector2(x, y),
				col, 0.0f, DirectX::SimpleMath::Vector2::Zero, fontScale);
		};

		const DirectX::SimpleMath::Vector4 bgFill(0.05f, 0.05f, 0.08f, 0.88f);
		for (size_t i = 0; i < bb->spellLoadout.size(); ++i)
		{
			const SpellSlotEntry& entry = bb->spellLoadout[i];
			const bool isSelected = (static_cast<int>(i) == activeIdx);
			const bool slotCanAfford = bb->HasAvailableMana(entry.manaCost);
			const float sx = baseX + static_cast<float>(i) * (slotSize + slotGap);
			const float sy = isSelected ? (baseY - 6.0f * uiScale) : baseY;

			DirectX::SimpleMath::Vector4 slotBorder = isSelected
				? frameColor
				: DirectX::SimpleMath::Vector4(0.42f, 0.36f, 0.24f, 0.78f);
			drawBox(sx, sy, slotSize, slotSize, isSelected ? borderPx : std::max(1.0f, borderPx * 0.7f), bgFill, slotBorder);

			if (isSelected)
			{
				const DirectX::SimpleMath::Vector4 innerBevel(slotBorder.x * 0.55f, slotBorder.y * 0.55f, slotBorder.z * 0.55f, 0.50f);
				drawBox(sx + borderPx * 1.5f, sy + borderPx * 1.5f, slotSize - borderPx * 3.0f, slotSize - borderPx * 3.0f, 1.0f,
					DirectX::SimpleMath::Vector4(0.0f, 0.0f, 0.0f, 0.0f), innerBevel);
			}

			if (ID3D11ShaderResourceView* crest = getCrestSRV(entry.iconStyle))
			{
				DirectX::SimpleMath::Vector4 crestTint = entry.accentColor;
				if (isSelected && isFlashingRed)
				{
					crestTint = DirectX::SimpleMath::Vector4(1.0f, 0.32f, 0.28f, 0.95f);
				}
				else if (!slotCanAfford)
				{
					crestTint.x *= 0.42f;
					crestTint.y *= 0.42f;
					crestTint.z *= 0.42f;
					crestTint.w *= 0.65f;
				}
				else if (!isSelected)
				{
					crestTint.w *= 0.78f;
				}
				m_resources->spriteBatch->Draw(
					crest,
					toRect(sx + pad, sy + pad, slotSize - pad * 2.0f, slotSize - pad * 2.0f),
					nullptr,
					crestTint);
			}

			wchar_t slotKeyBuf[16];
			swprintf_s(slotKeyBuf, L"[%zu]", i + 1);
			drawText(slotKeyBuf, sx + slotSize - 24.0f * uiScale, sy + slotSize - 20.0f * uiScale, 0.46f * uiScale,
				isSelected ? DirectX::SimpleMath::Vector4(0.98f, 0.88f, 0.48f, 1.0f) : DirectX::SimpleMath::Vector4(0.75f, 0.72f, 0.64f, 0.85f));

			wchar_t costBuf[32];
			if (entry.manaCost > 0.0f)
			{
				swprintf_s(costBuf, L"%.0f", entry.manaCost);
			}
			else
			{
				swprintf_s(costBuf, L"FREE");
			}
			const DirectX::SimpleMath::Vector4 costCol = (isSelected && isFlashingRed)
				? DirectX::SimpleMath::Vector4(1.0f, 0.30f, 0.26f, 1.0f)
				: (slotCanAfford ? DirectX::SimpleMath::Vector4(0.45f, 0.88f, 1.0f, 0.98f)
					: DirectX::SimpleMath::Vector4(0.95f, 0.42f, 0.38f, 0.95f));
			drawText(costBuf, sx + 5.0f * uiScale, sy + 3.0f * uiScale, 0.50f * uiScale, costCol);
		}

		const std::wstring wName = toWide(active->displayName);
		drawText(wName.c_str(), baseX, baseY + slotSize + 6.0f * uiScale, 0.72f * uiScale,
			DirectX::SimpleMath::Vector4(0.96f, 0.92f, 0.80f, 0.98f));

		wchar_t hintBuf[64];
		swprintf_s(hintBuf, L"[C] Switch Spell (Hold: 1)   [1-%zu] Select", bb->spellLoadout.size());
		drawText(hintBuf, baseX, baseY + slotSize + 28.0f * uiScale, 0.48f * uiScale,
			DirectX::SimpleMath::Vector4(0.76f, 0.70f, 0.56f, 0.86f));

		m_resources->spriteBatch->End();
		context->OMSetDepthStencilState(gameContext.commonStates.DepthDefault(), 0);
	}
}
