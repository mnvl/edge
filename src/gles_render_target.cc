// SPDX-License-Identifier: MIT
// Copyright (c) 2004-2026 Manvel Avetisian

#include <stdexcept>
#include <string>

#include "gles_render_target.h"

namespace edge
{

namespace
{

std::vector<std::shared_ptr<Texture>> textures(std::vector<std::shared_ptr<GLESTexture>> const &colors)
{
	return std::vector<std::shared_ptr<Texture>>(colors.begin(), colors.end());
}

/// Attaches layer @p layer of @p texture (-1: the texture as it is) at @p attachment of the bound framebuffer.
void attach(GLenum attachment, GLESTexture const &texture, int layer)
{
	if (texture.target() == GL_TEXTURE_2D)
		glFramebufferTexture2D(GL_FRAMEBUFFER, attachment, GL_TEXTURE_2D, texture.get(), 0);
	else if (texture.target() == GL_TEXTURE_CUBE_MAP)
		glFramebufferTexture2D(GL_FRAMEBUFFER, attachment, GL_TEXTURE_CUBE_MAP_POSITIVE_X + layer, texture.get(), 0);
	else
		glFramebufferTextureLayer(GL_FRAMEBUFFER, attachment, texture.get(), 0, layer);
}

}

struct GLESRenderTarget::DepthRenderbuffer
{
	std::shared_ptr<GLESContext> context;
	GLuint id = 0;

	DepthRenderbuffer(std::shared_ptr<GLESContext> const &gl, int width, int height, int samples):
		context(gl)
	{
		context->make_current();
		glGenRenderbuffers(1, &id);
		glBindRenderbuffer(GL_RENDERBUFFER, id);
		if (samples > 1)
			glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, width, height);
		else
			glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
	}

	~DepthRenderbuffer()
	{
		context->make_current();
		glDeleteRenderbuffers(1, &id);
	}
};

GLESRenderTarget::GLESRenderTarget(std::shared_ptr<GLESContext> const &context, int width, int height,
	std::vector<std::shared_ptr<GLESTexture>> const &colors, std::shared_ptr<GLESTexture> const &depth, int layer, int samples):
	GLESRenderTarget(context, width, height, colors, depth, layer, nullptr, samples)
{
}

GLuint GLESRenderTarget::depth_renderbuffer() const
{
	return depth_ ? depth_->id : 0;
}

GLESRenderTarget::GLESRenderTarget(std::shared_ptr<GLESContext> const &context, int width, int height,
	std::vector<std::shared_ptr<GLESTexture>> const &colors, std::shared_ptr<GLESTexture> const &depth, int layer,
	std::shared_ptr<DepthRenderbuffer> const &depth_renderbuffer, int samples):
	RenderTarget(width, height, textures(colors), depth, std::shared_ptr<Texture>(), layer),
	context_(context),
	depth_(depth_renderbuffer)
{
	if (depth && (!depth->is_depth() || depth->width() != width || depth->height() != height))
		throw std::logic_error("a GLES render target's readable depth must be a depth GLESTexture of its size");
	for (auto const &color : colors)
		if (color->is_depth() || color->width() != width || color->height() != height)
			throw std::logic_error("a GLES render target's colours must be colour GLESTextures of its size");
	if (layers() > 0 && layer < 0)
	{
		// a target of layers: its layers' targets draw them, with one depth where it is thrown away (a pass draws one layer, and clears
		// it first)
		std::shared_ptr<DepthRenderbuffer> const shared = depth ? nullptr : std::make_shared<DepthRenderbuffer>(context, width, height, 1);
		for (int i = 0; i < layers(); ++i)
			layer_targets_.push_back(std::shared_ptr<RenderTarget>(new GLESRenderTarget(context, width, height, colors, depth, i, shared, 1)));
		return;
	}
	if (!depth && !depth_)
		depth_ = std::make_shared<DepthRenderbuffer>(context, width, height, samples);
	samples_ = samples;
	context_->make_current();
	glGenFramebuffers(1, &framebuffer_);
	glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
	std::vector<GLenum> buffers;
	for (size_t i = 0; i < colors.size(); ++i)
	{
		if (samples > 1)
		{
			GLuint id = 0;
			glGenRenderbuffers(1, &id);
			sample_buffers_.push_back(id);
			glBindRenderbuffer(GL_RENDERBUFFER, id);
			glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, colors[i]->internal_format(), width, height);
			glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + static_cast<GLenum>(i), GL_RENDERBUFFER, id);
		}
		else
			attach(GL_COLOR_ATTACHMENT0 + static_cast<GLenum>(i), *colors[i], layer);
		buffers.push_back(GL_COLOR_ATTACHMENT0 + static_cast<GLenum>(i));
	}
	// fragment output i to attachment i (the framebuffer keeps it); none drawn or read for a target of depth alone
	if (buffers.empty())
		buffers.push_back(GL_NONE);
	glDrawBuffers(static_cast<GLsizei>(buffers.size()), buffers.data());
	glReadBuffer(colors.empty() ? GL_NONE : GL_COLOR_ATTACHMENT0);
	if (depth)
		attach(GL_DEPTH_ATTACHMENT, *depth, layer);
	else
		glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_->id);
	GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
	if (samples > 1 && status == GL_FRAMEBUFFER_COMPLETE)
	{
		glGenFramebuffers(1, &resolve_framebuffer_);
		glBindFramebuffer(GL_FRAMEBUFFER, resolve_framebuffer_);
		for (size_t i = 0; i < colors.size(); ++i)
			attach(GL_COLOR_ATTACHMENT0 + static_cast<GLenum>(i), *colors[i], layer);
		status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
	}
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	if (status != GL_FRAMEBUFFER_COMPLETE)
	{
		release();
		std::string formats;
		for (auto const &color : colors)
			formats += (formats.empty() ? "" : ", ") + to_string(color->pixel_format());
		throw std::runtime_error("GLES backend: a render target of colour pixel formats [" + formats
			+ "] is not a complete framebuffer (status " + std::to_string(status) + "): a format this device cannot draw into");
	}
	check_gl("creating a render target");
}

void GLESRenderTarget::resolve() const
{
	if (!resolve_framebuffer_)
		return;
	glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer_);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolve_framebuffer_);
	glDisable(GL_SCISSOR_TEST);        // (a blit obeys it)
	// an attachment at a time: a blit reads one, and draws into every draw buffer
	std::vector<GLenum> buffers(sample_buffers_.size(), GL_NONE);
	for (size_t i = 0; i < buffers.size(); ++i)
	{
		GLenum const attachment = GL_COLOR_ATTACHMENT0 + static_cast<GLenum>(i);
		glReadBuffer(attachment);
		buffers[i] = attachment;
		glDrawBuffers(static_cast<GLsizei>(buffers.size()), buffers.data());
		glBlitFramebuffer(0, 0, width_, height_, 0, 0, width_, height_, GL_COLOR_BUFFER_BIT, GL_NEAREST);
		buffers[i] = GL_NONE;
	}
	glReadBuffer(GL_COLOR_ATTACHMENT0);
}

void GLESRenderTarget::release()
{
	if (framebuffer_)
		glDeleteFramebuffers(1, &framebuffer_);
	if (resolve_framebuffer_)
		glDeleteFramebuffers(1, &resolve_framebuffer_);
	if (!sample_buffers_.empty())
		glDeleteRenderbuffers(static_cast<GLsizei>(sample_buffers_.size()), sample_buffers_.data());
}

GLESRenderTarget::~GLESRenderTarget()
{
	context_->make_current();
	release();
}

}
