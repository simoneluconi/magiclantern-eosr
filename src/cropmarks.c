// included in zebra.c
// always use cropmarkS in plural

static void bvram_mirror_clear();
static void clrscr_mirror();

static void cropmark_cache_update_signature();
static int cropmark_cache_is_valid();
static void default_movie_cropmarks();
static void black_bars();

void cropmark_clear_cache();

static struct bmp_file_t * cropmarks = 0;

static CONFIG_INT( "crop.enable", crop_enabled, 0);  // index of crop file
static CONFIG_INT( "crop.index", crop_index, 0); // index of crop file
static CONFIG_INT( "crop.movieonly", cropmark_movieonly, 0);
static CONFIG_INT("crop.playback", cropmarks_play, 0);

/* Frame guide: a centred rectangle of the chosen aspect ratio, fitted in the LV image the
 * camera shows (whatever its shape: 16:9, 3:2, 4:3, an anamorphic preview), drawn with
 * thin lines; the image outside it is darkened with a 50 % black pattern. Movie mode */
static CONFIG_INT("crop.guide", crop_guide, 0);
#ifdef FEATURE_CROPMARKS /* the menu */
static const char * crop_guide_names[] = { "OFF", "16:9", "4:3", "1.85:1", "2:1", "2.39:1", "1:1", "4:5", "9:16" };
#endif
static const uint16_t crop_guide_ratio[][2] = { { 0, 0 }, { 16, 9 }, { 4, 3 }, { 185, 100 }, { 2, 1 }, { 239, 100 }, { 1, 1 }, { 4, 5 }, { 9, 16 } };
static void crop_guide_to_mirror();
static int crop_guide_rect_sig();
#ifdef FEATURE_REC_NOTIFY
void rec_frame_draw();
#endif

static int cropmark_cache_dirty = 1;
static int crop_dirty = 0; // redraw cropmarks after some time (unit: 0.1s)

static int cropmarks_x = -1;
static int cropmarks_y = -1;

void crop_set_dirty(int value)
{
    crop_dirty = MAX(crop_dirty, value);
}

static int is_valid_cropmark_filename(char* filename)
{
    int n = strlen(filename);
    if ((n > 4) && (streq(filename + n - 4, ".BMP") || streq(filename + n - 4, ".bmp")) && (filename[0] != '.') && (filename[0] != '_'))
        return 1;
    return 0;
}

#define MAX_CROP_NAME_LEN 15
#define MAX_CROPMARKS 9
static int num_cropmarks = 0;
static int cropmarks_initialized = 0;
static char cropmark_names[MAX_CROPMARKS][MAX_CROP_NAME_LEN];

// Cropmark sorting code contributed by Nathan Rosenquist
static void sort_cropmarks()
{
    int i = 0;
    int j = 0;
    
    char aux[MAX_CROP_NAME_LEN];
    
    for (i=0; i<num_cropmarks; i++)
    {
        for (j=i+1; j<num_cropmarks; j++)
        {
            if (strcmp(cropmark_names[i], cropmark_names[j]) > 0)
            {
                strcpy(aux, cropmark_names[i]);
                strcpy(cropmark_names[i], cropmark_names[j]);
                strcpy(cropmark_names[j], aux);
            }
        }
    }
}

static void find_cropmarks()
{
    struct fio_file file;
    struct fio_dirent * dirent = FIO_FindFirstEx( "ML/CROPMKS/", &file );
    if( IS_ERROR(dirent) )
    {
        NotifyBox(2000, "ML/CROPMKS dir missing\n"
                        "Please copy all ML files!" );
        return;
    }
    int k = 0;
    do {
        if (file.mode & ATTR_DIRECTORY) continue; // is a directory
        if (is_valid_cropmark_filename(file.name))
        {
            if (k >= MAX_CROPMARKS)
            {
                NotifyBox(2000, "TOO MANY CROPMARKS (max=%d)", MAX_CROPMARKS);
                break;
            }
            snprintf(cropmark_names[k], MAX_CROP_NAME_LEN, "%s", file.name);
            k++;
        }
    } while( FIO_FindNextEx( dirent, &file ) == 0);
    FIO_FindClose(dirent);
    num_cropmarks = k;
    sort_cropmarks();
    cropmarks_initialized = 1;
}

static void reload_cropmark()
{
    int i = crop_index;
    static int old_i = -1;
    if (i == old_i) return; 
    old_i = i;
    //~ bmp_printf(FONT_LARGE, 0, 100, "reload crop: %d", i);

    if (cropmarks)
    {
        void* old_crop = cropmarks;
        cropmarks = 0;
        free(old_crop);
    }

    cropmark_clear_cache();
    
    if (!num_cropmarks) return;
    i = COERCE(i, 0, num_cropmarks-1);
    char bmpname[100];
    snprintf(bmpname, sizeof(bmpname), "ML/CROPMKS/%s", cropmark_names[i]);
    cropmarks = bmp_load(bmpname,1);
    if (!cropmarks) bmp_printf(FONT_LARGE, 0, 50, "LOAD ERROR %d:%s   ", i, bmpname);
}

static void
crop_toggle( void* priv, int sign )
{
    crop_index = MOD(crop_index + sign, num_cropmarks);
    //~ reload_cropmark(crop_index);
    crop_set_dirty(10);
}

static MENU_UPDATE_FUNC(crop_display)
{
    int index = crop_index;
    index = COERCE(index, 0, num_cropmarks-1);
    if (crop_enabled) MENU_SET_VALUE(
         num_cropmarks ? cropmark_names[index] : "N/A"
    );
    if (cropmark_movieonly && !is_movie_mode())
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Cropmarks are configured only for movie mode");
}

static MENU_UPDATE_FUNC(crop_display_submenu)
{
    int index = crop_index;
    index = COERCE(index, 0, num_cropmarks-1);
    MENU_SET_NAME(
        "Bitmap (%d/%d)",
         index+1, num_cropmarks
    );
    MENU_SET_VALUE(
        "%s",
         num_cropmarks ? cropmark_names[index] : "N/A"
    );

    if (info->can_custom_draw)
    {
        int h = 170;
        int w = h * 720 / 480;
        //~ int xc = 360 - w/2;
        int xc = 400;
        int yc = info->y + font_large.height * 3 + 10;
        BMP_LOCK( reload_cropmark(); )
        bmp_fill(0, xc, yc, w, h);
        BMP_LOCK( bmp_draw_scaled_ex(cropmarks, xc, yc, w, h, 0); )
        bmp_draw_rect(COLOR_WHITE, xc, yc, w, h);
    }
    
    MENU_SET_ICON(MNI_DICE, (num_cropmarks<<16) + index);
}

static MENU_UPDATE_FUNC(crop_guide_display)
{
    if (crop_guide && hdmi_code >= 5)
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Frame guides are not drawn on HDMI.");
}

#ifdef FEATURE_CROPMARKS
static struct menu_entry cropmarks_menu[] = {
    {
        .name = "Cropmarks",
        .priv = &crop_enabled,
        .update    = crop_display,
        .max = 1,
        .help = "Cropmarks or custom grids for framing.",
        .depends_on = DEP_GLOBAL_DRAW,
        .submenu_width = 710,
        .submenu_height = 250,
        .children =  (struct menu_entry[]) {
            {
                .name = "Bitmap",
                .priv = &crop_index, 
                .select = crop_toggle,
                .update    = crop_display_submenu,
                .icon_type = IT_DICE,
                .help = "You can draw your own cropmarks in Paint.",
            },
            {
                .name = "Show in photo mode",
                .priv = &cropmark_movieonly, 
                .max = 1,
                .choices = (const char *[]) {"ON", "OFF"},
                .help = "Cropmarks are mostly used in movie mode.",
            },
            {
                .name = "Show in PLAY mode",
                .priv = &cropmarks_play,
                .max = 1,
                .help = "You may also have cropmarks in Playback mode.",
            },
            MENU_EOL
        },
    },
    {
        .name = "Frame guide",
        .priv = &crop_guide,
        .update = crop_guide_display,
        .max = COUNT(crop_guide_names) - 1,
        .choices = crop_guide_names,
        .help = "Frame of this aspect ratio; outside it is darkened.",
        .help2 = "Fits the image shown: 16:9, open gate 3:2 / 4:3, anamorphic.",
        .depends_on = DEP_GLOBAL_DRAW | DEP_MOVIE_MODE,
    },
};
#endif

static void cropmark_draw_from_cache()
{
    uint8_t* B = bmp_vram();
    uint8_t* M = get_bvram_mirror();
    get_yuv422_vram();
    ASSERT(B);
    ASSERT(M);
    
    for (int i = os.y0; i < os.y_max; i++)
    {
        for (int j = os.x0; j < os.x_max; j++)
        {
            uint8_t p = B[BM(j,i)];
            uint8_t m = M[BM(j,i)];
            if (!(m & 0x80)) continue;
            if (p != 0 && p != 0x14 && p != 0x3 && p != m) continue;
            B[BM(j,i)] = m & ~0x80;
        }
    }
}

void cropmark_clear_cache()
{
#ifdef FEATURE_CROPMARKS
    BMP_LOCK(
        /* clear focus peaking, zebras, but leave the old cropmark */
        clrscr_mirror();
        
        /* default_movie_cropmarks needs the old cropmark info, for incremental redrawing */
        /* e.g. if the cropmark shifts a little, it won't redraw the entire thing */
        /* so don't delete it */
        //~ bvram_mirror_clear();
        
        /* fill bvram_mirror with new cropmarks */
        /* note: cropmark pixels are identified in mirror by 0x80 */
        /* this flag does not get transferred to real screen; it's only for mirror */
        default_movie_cropmarks();
        crop_guide_to_mirror();
    )
#endif
}

static int cropmarks_last_drawn_x = -1;
static int cropmarks_last_drawn_y = -1;

static void cropmarks_clear_last_frame()
{
    if (cropmarks_last_drawn_x != -1 && cropmarks_last_drawn_y != -1)
    {
        int x1 = (cropmarks_last_drawn_x >> 16);
        int x2 = (cropmarks_last_drawn_x & 0xFFFF);
        int y1 = (cropmarks_last_drawn_y >> 16);
        int y2 = (cropmarks_last_drawn_y & 0xFFFF);
        bmp_draw_rect(0, x1, y1, x2-x1, y2-y1);
        bmp_draw_rect(0, x1-1, y1-1, x2-x1+2, y2-y1+2);
        //~ draw_line(x1,y1,x2,y2,0);
        //~ draw_line(x1,y2,x2,y1,0);
        cropmarks_last_drawn_x = -1;
        cropmarks_last_drawn_y = -1;
    }
}

/* only for bitmap cropmarks: if there are any overriden cropmarks, show where they are */
static void cropmarks_draw_frame()
{
    if (cropmarks_x != -1 && cropmarks_y != -1)
    {
        int x1 = (cropmarks_x >> 16);
        int x2 = (cropmarks_x & 0xFFFF);
        int y1 = (cropmarks_y >> 16);
        int y2 = (cropmarks_y & 0xFFFF);
        bmp_draw_rect(COLOR_GRAY(70), x1, y1, x2-x1, y2-y1);
        bmp_draw_rect(COLOR_BLACK, x1-1, y1-1, x2-x1+2, y2-y1+2);
        //~ draw_line(x1,y1,x2,y2,COLOR_RED);
        //~ draw_line(x1,y2,x2,y1,COLOR_RED);
        cropmarks_last_drawn_x = cropmarks_x;
        cropmarks_last_drawn_y = cropmarks_y;
    }
}

static int cropmarks_last_x = -1;
static int cropmarks_last_y = -1;

static int cropmarks_frame_changed()    /* changed since last call to cropmarks_frame_save */
{
    return (cropmarks_last_x != cropmarks_x) || (cropmarks_last_y != cropmarks_y);
}

static void cropmarks_frame_save()
{
    cropmarks_last_x = cropmarks_x;
    cropmarks_last_y = cropmarks_y;
}

static int should_use_default_cropmarks()
{
    return 
        (!crop_enabled) ||
        (cropmark_movieonly && !is_movie_mode() && lv);
}


static void 
cropmark_draw()
{
    if (!get_global_draw()) return;

    get_yuv422_vram(); // just to refresh VRAM params
    clear_lv_afframe_if_dirty();

    #ifdef FEATURE_GHOST_IMAGE
    if (transparent_overlay && !transparent_overlay_hidden && !PLAY_MODE)
    {
        show_overlay();
        zoom_overlay_dirty = 1;
        cropmark_cache_dirty = 1;
    }
    #endif
    crop_dirty = 0;

    reload_cropmark(); // reloads only when changed

    if (cropmarks_frame_changed())
    {
        cropmarks_clear_last_frame();
    }

    // this is very fast
    if (cropmark_cache_is_valid())
    {
        clrscr_mirror();
        cropmark_draw_from_cache();
        //~ bmp_printf(FONT_MED, 50, 50, "crop cached");
        //~ info_led_blink(5, 10, 10);
        goto end;
    }

    if (should_use_default_cropmarks())
    {
        // Cropmarks disabled (or not shown in this mode)
        // Generate and draw default cropmarks
        cropmark_cache_update_signature();
        cropmark_clear_cache();
        cropmark_draw_from_cache();
        //~ info_led_blink(5,50,50);
        goto end;
    }
    
    if (cropmarks) 
    {
        // Cropmarks enabled, but cache is not valid
        if (!lv) msleep(500); // let the bitmap buffer settle, otherwise ML may see black image and not draw anything (or draw half of cropmark)
        clrscr_mirror(); // clean any remaining zebras / peaking
        cropmark_cache_update_signature();
        bvram_mirror_clear();

        if (hdmi_code >= 5 && is_pure_play_movie_mode())
        {   // exception: cropmarks will have some parts of them outside the screen
            bmp_draw_scaled_ex(cropmarks, BMP_W_MINUS+1, BMP_H_MINUS - 50, 960, 640, bvram_mirror);
        }
        else
            bmp_draw_scaled_ex(cropmarks, os.x0, os.y0, os.x_ex, os.y_ex, bvram_mirror);
        if (crop_guide)
        {
            /* the frame guide over the bitmap */
            crop_guide_to_mirror();
            cropmark_draw_from_cache();
        }
        //~ info_led_blink(5,50,50);
        //~ bmp_printf(FONT_MED, 50, 50, "crop regen");
        goto end;
    }

end:

    if (!should_use_default_cropmarks())
    {
        /* bitmap cropmarks and overriden default cropmarks? show a simple rectangle */
        cropmarks_draw_frame();
    }
    cropmarks_frame_save();
    cropmark_cache_dirty = 0;
    zoom_overlay_dirty = 1;
    crop_dirty = 0;
    #ifdef FEATURE_REC_NOTIFY
    /* back in the same step, so it doesn't blink. Last: when it goes, it asks for a redraw */
    rec_frame_draw();
    #endif
}

static int cropmark_cache_sig = 0;

static int cropmark_cache_get_signature()
{
    get_yuv422_vram(); // update VRAM params if needed
    int sig = 
        (
            should_use_default_cropmarks() 
                ? (cropmarks_x * 1601 + cropmarks_y * 481)          /* default cropmarks: they get burned in the bvram mirror */
                : (crop_index * 13579 + crop_enabled * 14567)       /* bitmap cropmarks: only the bitmap gets burned in the bvram mirror */
        )
        + (hdmi_code + EXT_MONITOR_RCA) * 315 +                     /* force redraw when changing display type (LCD, HDMI, SD) */
        os.x0*811 + os.y0*467 + os.x_ex*571 + os.y_ex*487 +         /* force redraw when bitmap parameters changed */
        crop_guide * 7919 + crop_guide_rect_sig() +                 /* frame guide, and the image it is fitted to */
        (is_movie_mode() ? 113 : 0) + video_mode_resolution * 8765; /* force redraw when video resolution changed, or when switching between video and photo mode */
    return sig;
}

static void cropmark_cache_update_signature()
{
    cropmark_cache_sig = cropmark_cache_get_signature();
}

static int cropmark_cache_is_valid()
{
    if (cropmark_cache_dirty) return 0; // some other ML task asked for redraw
    if (hdmi_code >= 5 && PLAY_MODE) return 0; // unusual geometry - better force full redraw every time
    
    int sig = cropmark_cache_get_signature(); // video mode changed => needs redraw
    if (cropmark_cache_sig != sig) return 0;
    
    return 1; // everything looks alright
}

static void
cropmark_redraw()
{
    if (!cropmarks_initialized) return;
    if (gui_menu_shown()) return; 
    if (!zebra_should_run() && !PLAY_OR_QR_MODE) return;
    if (digic_zoom_overlay_enabled()) return;
    BMP_LOCK(
        cropmark_draw(); 
    )
}

#if 0
void draw_cropmark_area()
{
    get_yuv422_vram();
    bmp_draw_rect(COLOR_BLUE, os.x0, os.y0, os.x_ex, os.y_ex);
    draw_line(os.x0, os.y0, os.x_max, os.y_max, COLOR_BLUE);
    draw_line(os.x0, os.y_max, os.x_max, os.y0, COLOR_BLUE);
    
    bmp_draw_rect(COLOR_RED, HD2BM_X(0), HD2BM_Y(0), HD2BM_DX(vram_hd.width), HD2BM_DY(vram_hd.height));
    draw_line(HD2BM_X(0), HD2BM_Y(0), HD2BM_X(vram_hd.width), HD2BM_Y(vram_hd.height), COLOR_RED);
    draw_line(HD2BM_X(0), HD2BM_Y(vram_hd.height), HD2BM_X(vram_hd.width), HD2BM_Y(0), COLOR_RED);
}

void show_apsc_crop_factor()
{
    int x_ex_crop = os.x_ex * 10/16;
    int y_ex_crop = os.y_ex * 10/16;
    int x_off = (os.x_ex - x_ex_crop)/2;
    int y_off = (os.y_ex - y_ex_crop)/2;
    bmp_draw_rect(COLOR_WHITE, os.x0 + x_off, os.y0 + y_off, x_ex_crop, y_ex_crop);
    bmp_draw_rect(COLOR_BLACK, os.x0 + x_off + 1, os.y0 + y_off + 1, x_ex_crop - 2, y_ex_crop - 2);
}
#endif

static void black_bars()
{
    if (!get_global_draw()) return;
    if (!is_movie_mode()) return;
    if (video_mode_resolution > 1) return; // these are only for 16:9
    int i,j;
    uint8_t * const bvram = bmp_vram();
    get_yuv422_vram();
    ASSERT(bvram);
    for (i = os.y0; i < MIN(os.y_max+1, BMP_H_PLUS); i++)
    {
        if (i < os.y0 + os.off_169 || i > os.y_max - os.off_169)
        {
            int newcolor = (i < os.y0 + os.off_169 - 2 || i > os.y_max - os.off_169 + 2) ? COLOR_BLACK : COLOR_BG;
            for (j = os.x0; j < os.x_max; j++)
            {
                if (bvram[BM(j,i)] == COLOR_BG)
                    bvram[BM(j,i)] = newcolor;
            }
        }
    }
}

static void FAST default_movie_cropmarks()
{
    if (!get_global_draw()) return;
    if (!lv) return;
    if (!is_movie_mode())
    {
        /* no default cropmarks in photo mode */
        bvram_mirror_clear();
        return;
    }
    
    int x,y;
    uint8_t * const bvram = bmp_vram();
    if (!bvram) return;
    uint8_t * const bvram_mirror = get_bvram_mirror();
    get_yuv422_vram();
    if (!bvram_mirror) return;

    int crop_x = cropmarks_x;
    int crop_y = cropmarks_y;
    
    if(crop_x == -1 || crop_y == -1)
    {
        #ifdef CONFIG_FACEYUV_LV
        /* the LV buffer is the recorded frame itself (16:9, or the whole
         * 3:2 / 4:3 with open gate): nothing to mask. A 16:9 frame would
         * only put its border on the image's first row where the image
         * starts a row above it (R6 EVF: a gray line at the top) */
        crop_x = (os.x0 << 16) | os.x_max;
        crop_y = (os.y0 << 16) | os.y_max;
        #else
        if(video_mode_resolution > 1) // 4:3
        {
            crop_x = ((os.x0 + os.off_43) << 16) | (os.x_max - os.off_43);
            crop_y = (os.y0 << 16) | os.y_max;
        }
        else
        {
            crop_x = (os.x0 << 16) | os.x_max;
            crop_y = ((os.y0 + os.off_169) << 16) | (os.y_max - os.off_169);
        }
        #endif
    }

    /*
        doesn't work with HDMI, please fix that, I don't have it
    */
    for (y = os.y0; y < MIN(os.y_max+1, BMP_H_PLUS); y++)
    {
        int x1 = (crop_x >> 16);
        int x2 = (crop_x & 0xFFFF);
        int y1 = (crop_y >> 16);
        int y2 = (crop_y & 0xFFFF);
        
        bool draw = (y < y1 || y > y2);

        /* the bars mask the LV image outside the recorded frame, so draw
         * them only over the image. Most LV buffers include the bars, but
         * some only hold the recorded frame (CONFIG_FACEYUV_LV, vram.c):
         * there a bar would only hide the camera's own graphics. */
        int lv_y = BM2LV_Y(y);
        bool image_row = (lv_y >= 0 && lv_y < vram_lv.height);

        for (x = os.x0; x < os.x_max; x++)
        {
            int newcolor = 0;
            int newcolor_with_flag = 0;
            int lv_x = BM2LV_X(x);
            bool image = image_row && lv_x >= 0 && lv_x < vram_lv.width;
            if (image && (draw || (x < x1 || x > x2)))
            {
                /* default cropmarks are black */
                /* border pixels should be brighter, to be visible in dark */
                int border = (x > x1-2 && x < x2+2 && y > y1-2 && y < y2+2);
                newcolor = border ? COLOR_GRAY(70) : COLOR_BLACK;
            }
            
            if (newcolor)
            {
                /* prevent zebras from drawing here */
                newcolor_with_flag = newcolor | 0x80;
            }

            int idx = BM(x,y);
            if (newcolor_with_flag != bvram_mirror[idx])
            {
                /* anything changed? */
                
                if (newcolor != bvram[idx] && (bvram_mirror[idx] & 0x80) && ((bvram_mirror[idx] & ~0x80) == bvram[idx]))
                {
                    /* pixel from the old cropmark? clear from the main screen too */
                    /* otherwise, cropmark_draw_from_cache will ignore those */
                    /* note: we could clear the entire screen, but redrawing everything looks ugly; incremental redraws look better */
                    bvram[idx] = 0;
                }
                
                bvram_mirror[idx] = newcolor_with_flag;
            }
        }
    }
}

/* the LV image on the screen, BMP coordinates [x1, x2) x [y1, y2), inside ML's LV area */
static int crop_guide_image(int * x1, int * y1, int * x2, int * y2)
{
#ifdef CONFIG_LV_IMAGE_RECT
    extern int lv_image_rect(int * x, int * y, int * w, int * h);
    int x, y, w, h;
    if (!lv_image_rect(&x, &y, &w, &h)) return 0;
    *x1 = x; *y1 = y; *x2 = x + w; *y2 = y + h;
#else
    get_yuv422_vram();
    if (!vram_lv.width || !vram_lv.height) return 0;
    *x1 = LV2BM_X(0); *x2 = LV2BM_X(vram_lv.width);
    *y1 = LV2BM_Y(0); *y2 = LV2BM_Y(vram_lv.height);
#endif
    *x1 = MAX(*x1, MAX(os.x0, BMP_W_MINUS));
    *y1 = MAX(*y1, MAX(os.y0, BMP_H_MINUS));
    *x2 = MIN(*x2, MIN(os.x_max, BMP_W_PLUS));
    *y2 = MIN(*y2, MIN(os.y_max, BMP_H_PLUS));
    return *x2 - *x1 >= 16 && *y2 - *y1 >= 16;
}

/* ML's top and bottom bars, when shown (as should_draw_bottom_bar, without its side
 * effects): the guide keeps out of their rows, which lie over the image when it fills
 * the screen (open gate 3:2). Rows [*t1, *t2) and [*b1, *b2), or empty */
static void crop_guide_bars(int * t1, int * t2, int * b1, int * b2)
{
    extern int get_ml_topbar_pos();
    extern int get_ml_bottombar_pos();
    *t1 = *t2 = *b1 = *b2 = 0;
    if (!get_global_draw() || !(lv_disp_mode == 0 || canon_gui_front_buffer_disabled())) return;
    #ifdef FEATURE_VERTICAL_INFO
    extern int vertical_info_turn();
    if (vertical_info_turn()) return;   /* no bars then */
    #endif
    int t = get_ml_topbar_pos(), b = get_ml_bottombar_pos();
    *t1 = t - 2; *t2 = t + 34;
    *b1 = b - 2; *b2 = b + 34;
}

static int crop_guide_rect_sig()
{
    int x1, y1, x2, y2, t1, t2, b1, b2;
    if (!crop_guide || !crop_guide_image(&x1, &y1, &x2, &y2)) return 0;
    crop_guide_bars(&t1, &t2, &b1, &b2);
    return x1 * 3 + y1 * 5 + x2 * 7 + y2 * 11 + t1 * 13 + b1 * 17;
}

/* the frame guide into bvram_mirror (cropmark pixels have 0x80): over the image only, a
 * white line on the guide's edge with a black one just outside it, and a 50 % black
 * pattern between that and the image's edge */
#ifdef FEATURE_RATE_BUTTON
/* the frame guide off, or back to the last one; 1: on */
static int crop_guide_toggle()
{
    static int last = 1;
    if (crop_guide) { last = crop_guide; crop_guide = 0; }
    else crop_guide = last;
    return crop_guide != 0;
}
#endif

static void crop_guide_to_mirror()
{
    if (!crop_guide || !lv || !is_movie_mode() || hdmi_code >= 5) return;
    if (crop_guide >= COUNT(crop_guide_ratio)) return;
    uint8_t * const m = get_bvram_mirror();
    if (!m) return;
    int x1, y1, x2, y2;
    if (!crop_guide_image(&x1, &y1, &x2, &y2)) return;

    /* the largest rectangle of the ratio in the image, centred */
    int iw = x2 - x1, ih = y2 - y1;
    int num = crop_guide_ratio[crop_guide][0], den = crop_guide_ratio[crop_guide][1];
    int gw = iw, gh = ih;
    if (iw * den > ih * num) gw = ih * num / den;
    else gh = iw * den / num;
    int gx1 = x1 + (iw - gw) / 2, gy1 = y1 + (ih - gh) / 2;
    int gx2 = gx1 + gw - 1, gy2 = gy1 + gh - 1;
    int t1, t2, b1, b2;
    crop_guide_bars(&t1, &t2, &b1, &b2);

    for (int y = y1; y < y2; y++)
    {
        if ((y >= t1 && y < t2) || (y >= b1 && y < b2)) continue;
        for (int x = x1; x < x2; x++)
        {
            int inside = x >= gx1 && x <= gx2 && y >= gy1 && y <= gy2;
            int c = 0;
            if (inside)
            {
                if (x == gx1 || x == gx2 || y == gy1 || y == gy2) c = COLOR_WHITE;
            }
            else if (x >= gx1 - 1 && x <= gx2 + 1 && y >= gy1 - 1 && y <= gy2 + 1)
                c = COLOR_BLACK;
            else if ((x + y) & 1)
                c = COLOR_BLACK;
            if (c) m[BM(x, y)] = c | 0x80;
        }
    }
}

#ifdef FEATURE_REC_NOTIFY
/* REC/STBY notify > Red frame: a red frame on the edge of the screen (in the EVF, of its 3:2
 * image area) while recording, whatever the shape of the movie (movtweaks.c). Its pixels are
 * marked in bvram_mirror (0x80) like the cropmarks, so the other overlays leave them alone.
 * Call it with the BMP lock held, also right after the screen was cleared: drawn again before
 * the next refresh, the frame doesn't blink */
struct rec_frame_rect { int x1, y1, x2, y2, t; };

#ifndef FEATURE_VRAM_RGBA
#define COLOR_REC_FRAME COLOR_RED   /* no opacity with a palette of Canon's */
#endif

/* Canon's REC label and time on the image: the frame leaves them free */
static int rec_frame_gap(int x, int y)
{
#ifdef REC_FRAME_GAPS
    static const struct { int evf, x1, y1, x2, y2; } gaps[] = REC_FRAME_GAPS;
    for (int i = 0; i < COUNT(gaps); i++)
    {
        if (x >= gaps[i].x1 && x < gaps[i].x2 && y >= gaps[i].y1 && y < gaps[i].y2
            && gaps[i].evf == EVF_DISPLAY_ACTIVE)
            return 1;
    }
#endif
    return 0;
}

/* the background of ML's bars with the frame in the corner they take it from (lvinfo.c): the
 * cropmark's colour next to the frame and the bar, or the bars' own. Not in the bar: after the
 * screen was cleared the bar may come first, and the cropmark then leaves its rows alone */
int rec_frame_bar_bg(int top)
{
    extern int rec_frame_size_now();
    uint8_t * const m = get_bvram_mirror();
    int t1, t2, b1, b2;
    crop_guide_bars(&t1, &t2, &b1, &b2);
    int y = top ? t2 + 2 : b1 - 3;
    if (y <= os.y0 || y >= os.y_max) return COLOR_BG_DARK;
    int c = m ? m[BM(os.x0 + rec_frame_size_now() + 2, y)] : 0;
    if (!(c & 0x80) || c == (COLOR_REC_FRAME | 0x80) || c == (COLOR_RED | 0x80) || c == 0x80) return COLOR_BG_DARK;
    return c & 0x7F;
}

static void rec_frame_paint(const struct rec_frame_rect * r, int color)
{
    uint8_t * const b = bmp_vram();
    uint8_t * const m = get_bvram_mirror();
    if (!b || !m) return;
    int bg1 = rec_frame_bar_bg(1), bg2 = rec_frame_bar_bg(0);
    int changed = 0;
    int t1, t2, b1, b2;
    crop_guide_bars(&t1, &t2, &b1, &b2);
    for (int y = r->y1; y < r->y2; y++)
    {
        int side = y >= r->y1 + r->t && y < r->y2 - r->t;
        int bar = (y >= t1 && y < t2) || (y >= b1 && y < b2);
        for (int x = r->x1; x < r->x2; x++)
        {
            if (side && x == r->x1 + r->t) x = r->x2 - r->t;
            int i = BM(x, y);
            if (color)
            {
                if (rec_frame_gap(x, y)) continue;
                /* ML's bars reach the edge of the screen: the frame goes over their background
                 * and the cropmark's (as in the mirror), behind their text */
                if (bar && b[i] != color && b[i] != COLOR_EMPTY && b[i] != COLOR_BG_DARK
                    && b[i] != (y < t2 ? bg1 : bg2) && (b[i] | 0x80) != m[i]) continue;
                if (b[i] != color) { b[i] = color; changed = 1; }
                m[i] = color | 0x80;
            }
            else if (m[i] == (COLOR_REC_FRAME | 0x80))
            {
                m[i] = 0;
                if (b[i] == COLOR_REC_FRAME) { b[i] = 0; changed = 1; }
            }
        }
    }
    if (changed) ml_refresh_display_needed = 1;
}

/* the image's area without ML's bars, for what has to stay inside the frame; 0: not known */
static int rec_frame_area(int size, int * x1, int * y1, int * x2, int * y2)
{
    if (!crop_guide_image(x1, y1, x2, y2)) return 0;
    /* ML's bars may lie over the image's edges (open gate 3:2): stay inside them */
    int t1, t2, b1, b2;
    crop_guide_bars(&t1, &t2, &b1, &b2);
    if (t1 < *y1 + size && t2 > *y1) *y1 = t2;
    int below = size;
    #ifdef EVF_BOTTOMBAR_LIFT
    /* Canon's REC time is between ML's bar and the image's edge */
    if (EVF_DISPLAY_ACTIVE) below += EVF_BOTTOMBAR_LIFT;
    #endif
    if (b1 < *y2 && b2 > *y2 - below) *y2 = b1;
    return 1;
}

void rec_frame_draw()
{
    extern int rec_frame_size_now();
    extern int rec_frame_over_canon_info();
    static struct rec_frame_rect old;       /* what is drawn; t = 0: nothing */
    struct rec_frame_rect r = { 0, 0, 0, 0, 0 };

    int size = rec_frame_size_now();
    if (size && RECORDING && lv && is_movie_mode() && hdmi_code < 5 && !gui_menu_shown()
        && !digic_zoom_overlay_enabled() && (zebra_should_run() || rec_frame_over_canon_info())
        && crop_guide_image(&r.x1, &r.y1, &r.x2, &r.y2))
    {
        /* the same place for every format and INFO screen (#31) */
        r.x1 = MAX(os.x0, BMP_W_MINUS);
        r.y1 = MAX(os.y0, BMP_H_MINUS);
        r.x2 = MIN(os.x_max, BMP_W_PLUS);
        r.y2 = MIN(os.y_max, BMP_H_PLUS);
        if (r.y2 - r.y1 >= 4 * size) r.t = size;
    }

    if (old.t && (old.t != r.t || old.x1 != r.x1 || old.y1 != r.y1 || old.x2 != r.x2 || old.y2 != r.y2))
    {
        rec_frame_paint(&old, 0);
        /* a cropmark or a frame guide may be under it */
        if (crop_guide || crop_enabled) { cropmark_cache_dirty = 1; crop_dirty = 1; }
    }
    if (r.t)
    {
        #ifdef FEATURE_VRAM_RGBA
        extern int get_rec_frame_alpha();
        indexed2rgb_set(COLOR_REC_FRAME, (get_rec_frame_alpha() << 24) | (indexed2rgb(COLOR_REC_FRAME) & 0xFFFFFF));
        #endif
        rec_frame_paint(&r, COLOR_REC_FRAME);
    }
    old = r;
}

/* keep a label at the top right (right edge, top row) inside the red frame; also in
 * standby, so that it doesn't move at REC */
void rec_frame_inside(int * right, int * top)
{
    extern int rec_frame_size_now();
    int x1, y1, x2, y2, size = rec_frame_size_now();
    if (!size || !rec_frame_area(size, &x1, &y1, &x2, &y2)) return;
    *right = MIN(*right, x2 - size - 2);
    *top = MAX(*top, y1 + size + 2);
}

/* the same for a graph of w x h pixels at x, y (x in multiples of 4), with its 1-pixel border */
void rec_frame_inside_box(int * x, int * y, int w, int h)
{
    extern int rec_frame_size_now();
    int x1, y1, x2, y2, size = rec_frame_size_now();
    if (!size || !rec_frame_area(size, &x1, &y1, &x2, &y2)) return;
    size += 2;
    *x = MIN(*x, x2 - size - w) & ~3;
    *x = MAX(*x, (x1 + size + 3) & ~3);
    *y = MAX(MIN(*y, y2 - size - h), y1 + size);
}
#endif

void set_movie_cropmarks(int x, int y, int w, int h)
{
    x = COERCE(x, os.x0+1, os.x_max-1);
    y = COERCE(y, os.y0+2, os.y_max-2);
    w = COERCE(w, 0, os.x_max-2 - x);
    h = COERCE(h, 0, os.y_max-4 - y);
    cropmarks_x = (x << 16) | (x + w);
    cropmarks_y = (y << 16) | (y + h);
}

void reset_movie_cropmarks()
{
    cropmarks_x = cropmarks_y = -1;
}

static void cropmark_step()
{
    /* cropmark frame changed and nobody asked for update? force an update now (once per second) */
    /* food for thought: could this replace the entire crop_set_dirty thingie? */
    static int aux = 0;
    if (!crop_dirty && should_run_polling_action(RECORDING ? 500 : 100, &aux) && cropmarks_frame_changed())
    {
        crop_dirty = 1;
    }

    if (crop_dirty && lv && zebra_should_run())
    {
        crop_dirty--;
        
        //~ bmp_printf(FONT_MED, 50, 100, "crop: cache=%d dirty=%d ", cropmark_cache_is_valid(), crop_dirty);

        // if cropmarks are disabled, we will still draw default cropmarks (fast)
        if (should_use_default_cropmarks()) 
            crop_dirty = MIN(crop_dirty, 2);
        
        // if cropmarks are cached, we can redraw them fast
        if (cropmark_cache_is_valid() && !should_draw_zoom_overlay() && !get_halfshutter_pressed())
            crop_dirty = MIN(crop_dirty, 2);
            
        if (crop_dirty == 0)
            cropmark_redraw();
    }
}
