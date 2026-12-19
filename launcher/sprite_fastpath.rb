# Faster character sprites (preload). Every map character has a sprite that the default scripts update
# each frame through several Ruby methods; on the Vita that is the largest part of a busy map's frame
# time. At the game's first frame this file checks, by bytecode checksum, that the game still uses the
# default Sprite_Character code (RPG Maker XP or VX Ace), and only then replaces its update with an
# equivalent shorter one. Any game that changed that code keeps its own update.
#
# What the shorter update skips, with the same picture on screen:
# - VX Ace: a sprite whose character has no graphic and no animation or balloon draws nothing, so its
#   source rectangle, position and blend values are left alone until it gets one. screen_x/screen_y are
#   read once per frame instead of twice.
# - XP: when nothing that feeds a sprite changed since its last update (graphic, position, scroll,
#   pattern, direction, opacity, blend, visibility, jump, priority, animation), the sprite already
#   shows the right thing; only the base sprite update runs.
#
# Set $hardrpg_sprite_fastpath = false in a per-game shim to keep the default update.
module HardRPGSpriteFastPath
  # CRC32 of each default method's bytecode as the engine's Ruby 3.1 compiles it, without line numbers.
  # A different Ruby, or a game that edited the method, gives a different checksum.
  VXA = {
    update: '52fcf90f', update_bitmap: '1047d1a3', graphic_changed?: 'b324582c', update_src_rect: 'cfc2e252',
    update_position: '901fccc9', update_other: '63604991', setup_new_effect: 'ed5b5181', move_animation: '95eeccef',
  }.freeze
  # The original Japanese release has update_position without the animation shift; Enterbrain's
  # VXAce_SP1 patch adds it by wrapping the original. Same behaviour as the English default.
  VXA_JP_POSITION = 'f9220b03'
  VXA_SP1_POSITION = '4c5bfa78'
  # MOG Anti Lag hides off-screen event sprites, then calls the default update kept as mog_anti_lag_update.
  VXA_MOG_UPDATE = 'e8daaae5'
  XP_SPRITE_UPDATE = '7a2df0e4'
  XP_CHARACTER = {
    screen_x: '081b0b95', screen_y: '8c3e76bd', screen_z: 'db1af308', bush_depth: 'b3e51d40', jumping?: '68c834ff',
  }.freeze

  class << self
    attr_reader :status

    def shape(a)
      return a unless a.is_a?(Array)
      if a[0] == 'YARVInstructionSequence/SimpleDataFormat'
        body = a[13].reject { |x| x.is_a?(Integer) || (x.is_a?(Symbol) && x.to_s.start_with?('RUBY_EVENT')) }
        return [a[10], a[11], body.map { |x| shape(x) }]
      end
      # invokesuper records the method name once it has run; compare without it.
      if a[0] == :invokesuper && a[1].is_a?(Hash)
        return [:invokesuper, a[1].reject { |k, _| k == :mid }, *a[2..].map { |x| shape(x) }]
      end
      a.map { |x| shape(x) }
    end

    def digest(meth)
      Zlib.crc32(Marshal.dump(shape(RubyVM::InstructionSequence.of(meth).to_a))).to_s(16).rjust(8, '0')
    end

    # True when klass defines name itself and its bytecode is the expected default.
    def default?(klass, name, want)
      meth = klass.instance_method(name)
      meth.owner == klass && digest(meth) == want
    rescue NameError
      false
    end

    def install
      return @status if @status
      return @status = 'off (disabled)' if $hardrpg_sprite_fastpath == false
      return @status = 'off (no bytecode access)' unless defined?(RubyVM::InstructionSequence) && defined?(Zlib)
      return @status = 'off (no Sprite_Character)' unless defined?(Sprite_Character)
      if defined?(RPG::Sprite) && Sprite_Character.superclass == RPG::Sprite
        install_xp
      elsif defined?(Sprite_Base) && Sprite_Character.superclass == Sprite_Base
        install_vxa
      elsif defined?(Oneshot) && defined?(RPG::Sprite) && Sprite_Character.method_defined?(:update_fast)
        install_oneshot
      else
        @status = 'off (unknown Sprite_Character)'
      end
    rescue StandardError => e
      @status = "off (#{e.class})"
    end

    # Methods the shorter update relies on. If a script redefines one after the fast path switched on
    # (a game that runs frames while its scripts are still loading), every sprite goes back to the
    # game's own update from then on.
    VXA_WATCH = %i[update_bitmap graphic_changed? update_src_rect update_position update_other setup_new_effect
                   move_animation vxace_sp1_update_position].freeze
    XP_WATCH = %i[screen_x screen_y screen_z bush_depth jumping?].freeze

    def watch(klass, names)
      klass.singleton_class.prepend(Module.new do
        define_method(:method_added) do |name|
          super(name)
          # Subclasses inherit this hook; only the watched class's own methods count.
          HardRPGSpriteFastPath.changed(klass, name) if equal?(klass) && names.include?(name)
        end
      end)
    end

    def changed(klass, name)
      return if $hardrpg_sprite_fastpath_off
      $hardrpg_sprite_fastpath_off = true
      @status = "off (#{klass}##{name} changed after start)"
    end

    def install_vxa
      target = :update
      unless default?(Sprite_Character, :update, VXA[:update])
        return @status = 'off (custom update)' unless default?(Sprite_Character, :update, VXA_MOG_UPDATE) &&
                                                        default?(Sprite_Character, :mog_anti_lag_update, VXA[:update])
        target = :mog_anti_lag_update
      end
      custom = VXA.keys.reject do |m|
        m == :update || default?(Sprite_Character, m, VXA[m]) ||
          (m == :update_position && default?(Sprite_Character, :update_position, VXA_SP1_POSITION) &&
           default?(Sprite_Character, :vxace_sp1_update_position, VXA_JP_POSITION))
      end
      return @status = "off (custom #{custom.join(', ')})" unless custom.empty?
      # The base sprite update: a real super for the default update; MOG keeps the default update under
      # another name, where super would look for Sprite_Base#mog_anti_lag_update, so it is called directly.
      base_call = target == :update ? 'super' : 'HardRPGSpriteFastPath.sprite_base_update.bind_call(self)'
      @sprite_base_update = Sprite_Base.instance_method(:update)
      Sprite_Character.send(:alias_method, :hardrpg_default_update, target)
      Sprite_Character.class_eval(<<~RUBY, __FILE__, __LINE__ + 1)
        def #{target}
          c = @character
          return hardrpg_default_update if !c || $hardrpg_sprite_fastpath_off
          #{base_call}
          return if @tile_id == 0 && @character_name && @character_name.empty? && @balloon_duration == 0 && !@animation &&
                    c.tile_id == 0 && c.character_name.empty? && c.character_index == @character_index &&
                    c.animation_id <= 0 && c.balloon_id <= 0
          update_bitmap
          update_src_rect
          sx = c.screen_x
          sy = c.screen_y
          move_animation(sx - x, sy - y) if @animation
          self.x = sx
          self.y = sy
          self.z = c.screen_z
          update_other
          update_balloon
          setup_new_effect
        end
      RUBY
      watch(Sprite_Character, VXA_WATCH)
      watch(Sprite_Base, [:update]) if target != :update
      @status = target == :update ? 'on (VX Ace)' : 'on (VX Ace, MOG Anti Lag)'
    end

    def sprite_base_update; @sprite_base_update; end

    # A character sprite at screen x, y (bottom centre, as XP places them) of size w x h, with a
    # 32-pixel margin, lies wholly outside the screen.
    def off_screen?(x, y, w, h)
      @sw ||= Graphics.width
      @sh ||= Graphics.height
      x + w / 2 < -32 || x - w / 2 > @sw + 32 || y < -32 || y - h > @sh + 32
    end

    def install_xp
      return @status = 'off (custom update)' unless default?(Sprite_Character, :update, XP_SPRITE_UPDATE)
      custom = XP_CHARACTER.reject { |m, want| default?(Game_Character, m, want) }.keys
      return @status = "off (custom Game_Character #{custom.join(', ')})" unless custom.empty?
      Sprite_Character.class_eval do
        alias_method :hardrpg_default_update, :update
        def update
          c = @character
          m = $game_map
          # Off screen: a sprite its last full update placed off screen draws nothing; while its
          # character stays off screen and no animation or effect runs, there is nothing to update.
          # Maps with hundreds of events move most of them off screen while the camera scrolls.
          if @hardrpg_off && !$hardrpg_sprite_fastpath_off && c.animation_id == 0 && !c.jumping? &&
             !@_animation && !@_loop_animation && @_whiten_duration == 0 && @_appear_duration == 0 &&
             @_escape_duration == 0 && @_collapse_duration == 0 && @_damage_duration == 0 &&
             HardRPGSpriteFastPath.off_screen?((c.real_x - m.display_x + 3) / 4 + 16,
                                               (c.real_y - m.display_y + 3) / 4 + 32, @hardrpg_cw, @hardrpg_ch)
            return
          end
          if @hardrpg_seen && !$hardrpg_sprite_fastpath_off && @tile_id == c.tile_id && @character_name == c.character_name &&
             @character_hue == c.character_hue && c.real_x == @hardrpg_rx && c.real_y == @hardrpg_ry &&
             m.display_x == @hardrpg_dx && m.display_y == @hardrpg_dy && c.pattern == @hardrpg_pattern &&
             c.direction == @hardrpg_direction && c.opacity == @hardrpg_opacity && c.blend_type == @hardrpg_blend &&
             c.transparent == @hardrpg_transparent && c.animation_id == 0 && !c.jumping? && !@hardrpg_jumping &&
             c.instance_variable_get(:@always_on_top) == @hardrpg_on_top
            super
            return
          end
          hardrpg_default_update
          @hardrpg_seen = true
          @hardrpg_rx = c.real_x
          @hardrpg_ry = c.real_y
          @hardrpg_dx = m.display_x
          @hardrpg_dy = m.display_y
          @hardrpg_pattern = c.pattern
          @hardrpg_direction = c.direction
          @hardrpg_opacity = c.opacity
          @hardrpg_blend = c.blend_type
          @hardrpg_transparent = c.transparent
          @hardrpg_jumping = c.jumping?
          @hardrpg_on_top = c.instance_variable_get(:@always_on_top)
          @hardrpg_cw = src_rect.width
          @hardrpg_ch = src_rect.height
          @hardrpg_off = HardRPGSpriteFastPath.off_screen?(x, y, @hardrpg_cw, @hardrpg_ch)
        end
      end
      watch(Game_Character, XP_WATCH)
      @status = 'on (XP)'
    end

    def oneshot_char_trans_exists?(translation_name)
      @oneshot_char_trans ||= {}
      v = @oneshot_char_trans[translation_name]
      return v unless v.nil?
      @oneshot_char_trans[translation_name] = File.exists?("Graphics/Characters/#{translation_name}.png")
    end

    def oneshot_lightmap_missing?(name)
      @oneshot_lightmap_missing ||= { '' => true }
      @oneshot_lightmap_missing[name] == true
    end

    def oneshot_mark_lightmap_missing(name)
      @oneshot_lightmap_missing ||= { '' => true }
      @oneshot_lightmap_missing[name] = true
    end

    def install_oneshot
      Sprite_Character.class_eval do
        alias_method :hardrpg_oneshot_default_update, :update
        alias_method :hardrpg_oneshot_default_update_fast, :update_fast

        def update
          return hardrpg_oneshot_default_update if $hardrpg_sprite_fastpath_off
          c = @character
          @vita_has_light = !@light_sprite.bitmap.nil? if @vita_has_light.nil?

          # Graphic change check (must run first so @cw/@ch/ox/oy are always valid)
          if @tile_id != c.tile_id ||
             @character_name != c.character_name ||
             @character_hue != c.character_hue
            @tile_id = c.tile_id
            @character_name = c.character_name
            @character_hue = c.character_hue
            @vita_last_sx = nil
            @vita_last_sy = nil
            @vita_last_x = nil
            @vita_last_y = nil
            @vita_last_z = nil
            @vita_last_op = nil
            @vita_last_vis = nil
            @vita_last_bd = nil
            @vita_last_lvp = nil
            if @tile_id >= 384
              @sprite.bitmap = RPG::Cache.tile($game_map.tileset_name, @tile_id, c.character_hue)
              @light_sprite.bitmap = nil
              @light_sprite.visible = false
              @vita_has_light = false
              @sprite.src_rect.set(0, 0, 32, 32)
              self.ox = 16
              self.oy = 32
            else
              name = @character_name
              if name.empty?
                @sprite.bitmap = RPG::Cache.character(name, c.character_hue)
              else
                translation_name = "#{$persistent.langcode}/#{name}"
                if HardRPGSpriteFastPath.oneshot_char_trans_exists?(translation_name)
                  @sprite.bitmap = RPG::Cache.character(translation_name, c.character_hue)
                else
                  @sprite.bitmap = RPG::Cache.character(name, c.character_hue)
                end
              end
              if HardRPGSpriteFastPath.oneshot_lightmap_missing?(name)
                @light_sprite.bitmap = nil
                @light_sprite.visible = false
                @vita_has_light = false
              else
                begin
                  @light_sprite.bitmap = RPG::Cache.lightmap(name)
                  @light_sprite.visible = true
                  @vita_has_light = true
                rescue
                  HardRPGSpriteFastPath.oneshot_mark_lightmap_missing(name)
                  @light_sprite.bitmap = nil
                  @light_sprite.visible = false
                  @vita_has_light = false
                end
              end
              @cw = @sprite.bitmap.width / 4
              @ch = @sprite.bitmap.height / 4
              self.ox = @cw / 2
              self.oy = @ch
            end
          end

          vis = !c.transparent
          op = c.opacity
          has_light = @vita_has_light
          @vita_offscreen = false

          # Invisible / zero-opacity sprites (e.g. Barrens phosphor sparkles waiting
          # between flashes) skip transform, src_rect, and light sprite work.
          if (!vis || op == 0) && c.animation_id == 0 && !@sprite.effect?
            if @vita_last_vis != vis
              @sprite.visible = vis
              @light_sprite.visible = vis if has_light
              @vita_last_vis = vis
            end
            if @vita_last_op != op
              @sprite.opacity = op
              @light_sprite.opacity = op if has_light
              @vita_last_op = op
            end
            return
          end

          @sprite.update
          if has_light
            lvp = $game_screen.tone.blank? ? @viewport : @light_viewport
            if @vita_last_lvp != lvp
              @light_sprite.viewport = lvp
              @vita_last_lvp = lvp
            end
            @light_sprite.update
          end

          if @vita_last_vis != vis
            @sprite.visible = vis
            @light_sprite.visible = vis if has_light
            @vita_last_vis = vis
          end

          if @tile_id == 0
            sx = c.pattern * @cw
            sy = (c.direction - 2) / 2 * @ch
            if @vita_last_sx != sx || @vita_last_sy != sy
              @sprite.src_rect.set(sx, sy, @cw, @ch)
              @light_sprite.src_rect.set(sx, sy, @cw, @ch) if has_light
              @vita_last_sx = sx
              @vita_last_sy = sy
            end
          end

          nx = c.screen_x
          ny = c.screen_y
          nz = c.screen_z(@ch)
          if @vita_last_x != nx
            @sprite.x = nx
            @light_sprite.x = nx if has_light
            @vita_last_x = nx
          end
          if @vita_last_y != ny
            @sprite.y = ny
            @light_sprite.y = ny if has_light
            @vita_last_y = ny
          end
          if @vita_last_z != nz
            @sprite.z = nz
            @light_sprite.z = nz if has_light
            @vita_last_z = nz
          end

          if @vita_last_op != op
            @sprite.opacity = op
            @light_sprite.opacity = op if has_light
            @vita_last_op = op
          end

          bt = c.blend_type
          if @vita_last_bt != bt
            @sprite.blend_type = bt
            @vita_last_bt = bt
          end

          bd = c.bush_depth
          if @vita_last_bd != bd
            @sprite.bush_depth = bd
            @light_sprite.bush_depth = bd if has_light
            @vita_last_bd = bd
          end

          if c.animation_id != 0
            animation = $data_animations[c.animation_id]
            animation(animation, true)
            c.animation_id = 0
          end
        end

        def update_fast
          return hardrpg_oneshot_default_update_fast if $hardrpg_sprite_fastpath_off
          if @character.animation_id == 0 && !@sprite.effect?
            unless @vita_offscreen
              @sprite.visible = false
              @light_sprite.visible = false if @vita_has_light
              @vita_last_vis = false
              @vita_offscreen = true
            end
            return
          end
          @vita_offscreen = false
          hardrpg_oneshot_default_update_fast
        end
      end
      @status = 'on (OneShot)'
    end
  end
end

# Installed at the first frame; by then a game's script sections have normally all run (the change
# guard above covers games that draw frames earlier).
class << Graphics
  alias_method :hardrpg_sprite_fastpath_update, :update
  def update(*args)
    HardRPGSpriteFastPath.install unless HardRPGSpriteFastPath.status
    hardrpg_sprite_fastpath_update(*args)
  end
end
