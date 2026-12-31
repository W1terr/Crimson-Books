#pragma once

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11RenderTargetView;
struct ID3D11ShaderResourceView;
struct ID3D11Texture2D;

// Makes what somebody else draws half see-through: the picture as it was before is laid over it again. For displays of other
// mods, whose own drawing can't be told to fade. Render thread only.
class ScreenMix
{
public:
	bool Keep(ID3D11DeviceContext* a_context);  // the picture that is drawn on now; false: it can't be kept
	void Mix(float a_before);                   // since Keep(): 0 = as drawn, 1 = as if nothing had been drawn
	void Drop();                                // (its memory, when no fading goes on)

private:
	ID3D11DeviceContext*      context{ nullptr };  // since Keep(), until Mix()
	ID3D11RenderTargetView*   target{ nullptr };
	ID3D11Texture2D*          copy{ nullptr };
	ID3D11ShaderResourceView* view{ nullptr };
	unsigned                  width{ 0 };
	unsigned                  height{ 0 };
	int                       format{ 0 };
};
