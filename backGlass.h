#pragma once
#include "typedefs3D.h"

class RenderDevice;

class BackGlass
{
public:
   BackGlass(RenderDevice* const device, Texture * backgroundFallback);
   ~BackGlass();
   void Render();
   void GetDMDPos(float& DMDposx, float& DMDposy, float& DMDwidth, float& DMDheight);
   // Castcade: the watched player's backglass is no longer drawn (Player::CastcadeDropWatchPup calls this before it
   // deletes the texture's sampler): this backglass's own sampler and layout are put back
   void CastcadeWatchEnded();

private:
   RenderDevice* m_pd3dDevice;
   BaseTexture* m_loaded_image; 
   Texture* m_backgroundFallback;
   Sampler* m_backgroundTexture;
   int2 m_backglass_dmd;
   unsigned int m_backglass_dmd_width;
   unsigned int m_backglass_dmd_height;
   float m_dmd_height;
   float m_dmd_width;
   Vertex2D m_dmd;
   unsigned int m_backglass_grill_height;
   unsigned int m_backglass_width;
   unsigned int m_backglass_height;

   static constexpr float m_backglass_scale = 1.2f;

   // Castcade (I11.5.2.2): while this table watches another player, Render draws that player's backglass picture
   // (Player::m_castcadeWatchPup) in place of this PC's captured one, with the layout of a captured one. Render
   // adopts the texture it draws (m_backgroundTexture, the sizes, the DMD place, the box), and TextureManager::
   // UnloadTexture deletes the watched texture's sampler at the end of the watch: so this backglass's own sampler
   // and layout are kept here before the first watched frame and put back when the watch ends.
   struct CastcadeSaved
   {
      Sampler* backgroundTexture;
      unsigned int backglass_width, backglass_height;
      float dmd_width, dmd_height;
      Vertex2D dmd;
      float box[4];
   };
   bool m_castcadeSavedSet = false;
   CastcadeSaved m_castcadeSaved;
   float m_box[4] = { 0.f, 0.f, 0.f, 0.f }; // the backBoxSize this backglass set last
   void SetBox(const float x, const float y, const float z, const float w);
};
