/* Host-only regression fixture; uses the unchanged production frame parser. */
#define main sfas_existing_frame_tests_main
#include "../native/frames/tests/frames_test.c"
#undef main

static void blocked_by(const char *above_game) {
    restore();
    int64_t now = mono() - 10 * MS;
    start(10 * MS);
    row(now - 10 * MS);
    sfas_frames *s = sfas_frames_new();
    sfas_frame_batch batch;
    assert(s);
    assert(sample(s, &batch) == SFAS_F_WARMUP);
    row(now);
    assert(sample(s, &batch) == SFAS_F_OK);
    focus f = parsed(); /* Displays/focus remain unchanged for this test. */
    char overlay[2048];
    assert(strlen(above_game) + sizeof(WHEAD VISIBLE) + 20 < sizeof(overlay));
    snprintf(overlay, sizeof(overlay), "%s%s Window #1 %s Window #2 Window{123 u0 Wallpaper}:\n", WHEAD, above_game, GAMEWIN);
    assert(strlen(overlay) < sizeof(view));
    strcpy(view, overlay);
    assert(!visible(overlay, &f));
    assert(sample(s,&batch)==SFAS_F_OVERLAY&&zero(&batch));
    assert(s->anchor==0);
    sfas_foreground proof={0};
    assert(sfas_frames_observe(s,games,1,&batch,&proof)==SFAS_F_OVERLAY);
    assert(proof.gate==SFAS_GATE_OVERLAY&&!proof.frame_readable&&zero(&batch));
    sfas_frames_free(s);
}

static void bounded_cue(void){
    const char sampleToast[]=" Window #0 Window{f00 u0 Toast}:\n mDisplayId=0\n mOwnerUid=10166 showForAllUsers=false package=com.android.systemui\n mAttrs={(0,0)(wrapxwrap) ty=TOAST fmt=TRANSLUCENT\n fl=NOT_FOCUSABLE NOT_TOUCHABLE KEEP_SCREEN_ON\n Frames: display=[0,0][1272,2772] frame=[500,2400][700,2500] last=[500,2400][700,2500]\n mViewVisibility=0x0 mHaveFrame=true mObscured=false\n isVisible=true\n";
    char raw[2048],buf[2048];
    snprintf(raw,sizeof(raw),"%s%s Window #1 %s Window #2 Window{123 u0 Wallpaper}:\n",WHEAD,sampleToast,GAMEWIN);
    focus f=parsed();strcpy(buf,raw);assert(!visible(buf,&f));strcpy(buf,raw);assert(visible_mode(buf,&f,10166));
    strcpy(buf,raw);assert(!visible_mode(buf,&f,10000));
    const char *reject[][2]={{"ty=TOAST","ty=APPLICATION_OVERLAY"},{"NOT_TOUCHABLE ",""},{"KEEP_SCREEN_ON","DIM_BEHIND"},
        {"[500,2400][700,2500]","[0,0][1272,2772]"},{"package=com.android.systemui","package=com.example.game"},{"u0 Toast}","u0 Popup}"}};
    for(size_t i=0;i<sizeof(reject)/sizeof(*reject);++i){sub(buf,raw,reject[i][0],reject[i][1]);assert(!visible_mode(buf,&f,10166));}
    restore();int64_t now=mono()-10*MS;sfas_frames *s=sfas_frames_new();sfas_frame_batch b;
    start(10*MS);row(now-10*MS);assert(sample(s,&b)==SFAS_F_WARMUP);row(now);assert(sample(s,&b)==SFAS_F_OK);
    sfas_frames_rearm(s);assert(sample(s,&b)==SFAS_F_WARMUP);assert(b.n==0);
    row(now+1000);assert(sample(s,&b)==SFAS_F_GAP);
    sfas_frames_free(s);
}
int main(void) {
    bounded_cue();
    /* A passive notification record has no extra WMS block, as in the
     * successful baseline in blocked_by(). That is an input premise, not
     * a device claim about SystemUI. */
    blocked_by(" Window #0 Window{f00 u0 Toast}:\n"
               " mDisplayId=0\n mAttrs={(0,0)(wrapxwrap) ty=TOAST\n"
               " fl=NOT_FOCUSABLE NOT_TOUCHABLE\n Frames: frame=[500,2400][700,2500]\n"
               " isVisible=true\n");
    blocked_by(" Window #0 Window{f01 u0 NotificationShade}:\n"
               " mDisplayId=0\n mAttrs={(0,0)(fillxfill) ty=NOTIFICATION_SHADE\n"
               " Frames: frame=[0,0][1272,2772]\n isVisible=true\n");
    puts("PASS: unchanged WMS baseline accepted; visible Toast/Shade refused, batch cleared, anchor reset");
    return 0;
}
