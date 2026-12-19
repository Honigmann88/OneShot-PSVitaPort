/*
** viewport.cpp
**
** This file is part of mkxp.
**
** Copyright (C) 2013 - 2021 Amaryllis Kulla <ancurio@mapleshrine.eu>
**
** mkxp is free software: you can redistribute it and/or modify
** it under the terms of the GNU General Public License as published by
** the Free Software Foundation, either version 2 of the License, or
** (at your option) any later version.
**
** mkxp is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
** You should have received a copy of the GNU General Public License
** along with mkxp.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "viewport.h"

#include "sharedstate.h"
#include "etc.h"
#include "util.h"
#include "quad.h"
#include "glstate.h"
#include "graphics.h"

#include <SDL_rect.h>
#include <cmath>

#include "sigslot/signal.hpp"

struct ViewportPrivate
{
	/* Needed for geometry changes */
	Viewport *self;

	Rect *rect;
	sigslot::connection rectCon;

	Color *color;
	Tone *tone;

	IntRect screenRect;
	int isOnScreen;

	bool debugFirstComposite = false;
	bool debugLastDark = false;
	size_t debugLastElems = 0;
	int debugLastToneR = 0, debugLastToneG = 0, debugLastToneB = 0, debugLastToneGray = 0;
	int debugLastColorA = 0;

	EtcTemps tmp;

	ViewportPrivate(int x, int y, int width, int height, Viewport *self)
	    : self(self),
	      rect(&tmp.rect),
	      color(&tmp.color),
	      tone(&tmp.tone),
	      isOnScreen(false)
	{
		rect->set(x, y, width, height);
		updateRectCon();
	}

	~ViewportPrivate()
	{
		rectCon.disconnect();
	}

	void onRectChange()
	{
		self->geometry.rect = rect->toIntRect();
		self->notifyGeometryChange();
		recomputeOnScreen();
	}

	void updateRectCon()
	{
		rectCon.disconnect();
		rectCon = rect->valueChanged.connect
		        (&ViewportPrivate::onRectChange, this);
	}

	void recomputeOnScreen()
	{
		SDL_Rect r1 = { screenRect.x, screenRect.y,
		                screenRect.w, screenRect.h };

		SDL_Rect r2 = { rect->x,     rect->y,
		                rect->width, rect->height };

		SDL_Rect result;
		isOnScreen = SDL_IntersectRect(&r1, &r2, &result);
	}

	bool needsEffectRender(bool flashing)
	{
		bool rectEffective = !rect->isEmpty();
		bool colorToneEffective = color->hasEffect() || tone->hasEffect() || flashing;

		return (rectEffective && colorToneEffective && isOnScreen);
	}
};

Viewport::Viewport(int x, int y, int width, int height)
    : SceneElement(*shState->screen(), 0, 0, true),
      sceneLink(this)
{
	initViewport(x, y, width, height);
}

Viewport::Viewport(Rect *rect)
    : SceneElement(*shState->screen(), 0, 0, true),
      sceneLink(this)
{
	initViewport(rect->x, rect->y, rect->width, rect->height);
}

Viewport::Viewport()
    : SceneElement(*shState->screen(), 0, 0, true),
      sceneLink(this)
{
	const Graphics &graphics = shState->graphics();
	initViewport(0, 0, graphics.width(), graphics.height());
}

void Viewport::initViewport(int x, int y, int width, int height)
{
	p = new ViewportPrivate(x, y, width, height, this);

	/* Set our own geometry */
	geometry.rect = IntRect(x, y, width, height);

	/* Handle parent geometry */
	onGeometryChange(scene->getGeometry());
	oneshotMapDebugLog("VP_NEW vp=%p rect=(%d,%d,%d,%d) onScreen=%d",
	                   (void *)this, x, y, width, height, p->isOnScreen);
}

Viewport::~Viewport()
{
	dispose();
}

void Viewport::update()
{
	guardDisposed();

	Flashable::update();
}

DEF_ATTR_RD_SIMPLE(Viewport, OX,   int,   geometry.orig.x)
DEF_ATTR_RD_SIMPLE(Viewport, OY,   int,   geometry.orig.y)

DEF_ATTR_SIMPLE(Viewport, Rect,  Rect&,  *p->rect)
DEF_ATTR_SIMPLE(Viewport, Color, Color&, *p->color)
DEF_ATTR_SIMPLE(Viewport, Tone,  Tone&,  *p->tone)

void Viewport::setOX(int value)
{
	guardDisposed();

	if (geometry.orig.x == value)
		return;

	geometry.orig.x = value;
	notifyGeometryChange();
}

void Viewport::setOY(int value)
{
	guardDisposed();

	if (geometry.orig.y == value)
		return;

	geometry.orig.y = value;
	notifyGeometryChange();
}

void Viewport::initDynAttribs()
{
	p->rect = new Rect(*p->rect);
	p->color = new Color;
	p->tone = new Tone;

	p->updateRectCon();
}

/* Scene */
void Viewport::composite()
{
	if (emptyFlashFlag)
		return;

	bool renderEffect = p->needsEffectRender(flashing);
	{
		const bool isDark =
		    (p->tone->red <= -200 && p->tone->green <= -200 && p->tone->blue <= -200) ||
		    (p->color->alpha >= 200 && p->color->red < 32 && p->color->green < 32 && p->color->blue < 32);
		const int tr = int(p->tone->red);
		const int tg = int(p->tone->green);
		const int tb = int(p->tone->blue);
		const int tgr = int(p->tone->gray);
		const int ca = int(p->color->alpha);
		const size_t elems = elements.getSize();
		if (!p->debugFirstComposite || isDark != p->debugLastDark ||
		    ((p->debugLastElems == 0) != (elems == 0)) ||
		    std::abs(tr - p->debugLastToneR) >= 64 ||
		    std::abs(tg - p->debugLastToneG) >= 64 ||
		    std::abs(tb - p->debugLastToneB) >= 64 ||
		    std::abs(ca - p->debugLastColorA) >= 64) {
			p->debugFirstComposite = true;
			p->debugLastDark = isDark;
			p->debugLastElems = elems;
			p->debugLastToneR = tr;
			p->debugLastToneG = tg;
			p->debugLastToneB = tb;
			p->debugLastToneGray = tgr;
			p->debugLastColorA = ca;
			oneshotMapDebugLog(
			    "VP_COMP vp=%p z=%d elems=%lu onScreen=%d emptyFlash=%d eff=%d dark=%d "
			    "rect=(%d,%d,%d,%d) tone=(%.0f,%.0f,%.0f,%.0f) color=(%.0f,%.0f,%.0f,%.0f) bright=%d",
			    (void *)this, getZ(), static_cast<unsigned long>(elems),
			    p->isOnScreen, (int)emptyFlashFlag, (int)renderEffect, (int)isDark,
			    p->rect->x, p->rect->y, p->rect->width, p->rect->height,
			    p->tone->red, p->tone->green, p->tone->blue, p->tone->gray,
			    p->color->red, p->color->green, p->color->blue, p->color->alpha,
			    shState->graphics().getBrightness());
		}
	}

	if (elements.getSize() == 0 && !renderEffect)
		return;

	/* Pure-black tone (-255, -255, -255) subtracts >= 1.0 from every RGB pixel
	 * inside the viewport rect regardless of its contents or gray level. Skip
	 * compositing child elements; requestViewportRender fills the rect black
	 * and applies any color/flash overlay on top. */
	const bool tonePureBlack =
	    renderEffect &&
	    p->tone->red <= -255.0 &&
	    p->tone->green <= -255.0 &&
	    p->tone->blue <= -255.0;

	/* Setup scissor */
	glState.scissorTest.pushSet(true);
	glState.scissorBox.pushSet(p->rect->toIntRect());

	if (!tonePureBlack)
		Scene::composite();

	/* If any effects are visible, request parent Scene to
	 * render them. */
	if (renderEffect)
		scene->requestViewportRender
		        (p->color->norm, flashColor, p->tone->norm);

	glState.scissorBox.pop();
	glState.scissorTest.pop();
}

/* SceneElement */
void Viewport::draw()
{
	composite();
}

void Viewport::onGeometryChange(const Geometry &geo)
{
	p->screenRect = geo.rect;
	p->recomputeOnScreen();
}

void Viewport::releaseResources()
{
	oneshotMapDebugLog("VP_DEL vp=%p z=%d elems=%lu tone=(%.0f,%.0f,%.0f,%.0f) color=(%.0f,%.0f,%.0f,%.0f)",
	                   (void *)this, getZ(), static_cast<unsigned long>(elements.getSize()),
	                   p->tone->red, p->tone->green, p->tone->blue, p->tone->gray,
	                   p->color->red, p->color->green, p->color->blue, p->color->alpha);
	unlink();

	delete p;
}


ViewportElement::ViewportElement(Viewport *viewport, int z, int spriteY)
    : SceneElement(viewport ? *viewport : *shState->screen(), z, spriteY),
      m_viewport(viewport)
{
	if (rgssVer == 1 && viewport)
		viewportDispCon = viewport->wasDisposed.connect(&ViewportElement::viewportElementDisposal, this);
}

Viewport *ViewportElement::getViewport() const
{
	return m_viewport;
}

/* Off only for timing tests (HardRPGNative.viewport_same_skip = false). */
bool g_viewportSameSkip = true;

void ViewportElement::setViewport(Viewport *viewport)
{
	Scene &target = viewport ? *viewport : *shState->screen();
	if (g_viewportSameSkip && m_viewport == viewport && scene == &target && link.next)
		return;

	m_viewport = viewport;
	
	viewportDispCon.disconnect();
	if (rgssVer == 1 && viewport)
		viewportDispCon = viewport->wasDisposed.connect(&ViewportElement::viewportElementDisposal, this);
	
	if (g_viewportSameSkip && scene == &target && link.next)
	{
		/* Already in this scene. Its list is kept sorted by draw order (Z, then sprite Y,
		 * then creation order, so no two elements tie), and removing and inserting again
		 * would put the element back where it is. Some scripts set the same viewport on
		 * every sprite every frame, and each insert walks the whole list. */
		onGeometryChange(target.getGeometry());
	}
	else
	{
		setScene(target);
	}
	onViewportChange();
	onGeometryChange(scene->getGeometry());
}

void ViewportElement::viewportElementDisposal()
{
	viewportDispCon.disconnect();
	Disposable *self = dynamic_cast<Disposable*>(this);
	if(self != nullptr)
		self->dispose();
}

ViewportElement::~ViewportElement()
{
	viewportDispCon.disconnect();
}
