#include "voice.h"

#include <stdint.h>
#include <string.h>

#include "audio.h"
#include "board_config.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_timer.h"
#include "face.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "gemini.h"
#include "net.h"
#include "playback.h"
#include "presence.h"
#include "settings.h"
#include "sound.h"
#include "wake.h"

static const char *TAG = "voice";

#define MIC_SAMPLES 2400
// La session s'ouvre souvent en 1,3 s, parfois en plus de 4 s sur un Wi-Fi faible. La parole
// attend en PSRAM, sinon le début de la question était perdu.
#define MIC_HOLD_SAMPLES (BOARD_AUDIO_SAMPLE_RATE * 10)
#define FOLLOW_DRAIN_US 400000
// Pour enchaîner sans « Hey Nova », il faut une vraie parole : un bruit de 30 ms suffisait, et la
// carte relançait la conversation toute seule. Parole mesurée entre 600 et 1300, silence sous 200.
#define FOLLOW_MIN_LEVEL 500
#define FOLLOW_MIN_CHUNKS 25           // environ un quart de seconde de parole
#define FOLLOW_GAP_US 300000           // au-delà de ce silence, le compte repart de zéro
// Doit couvrir le temps de confirmer la parole, sinon le début de la réponse est perdu.
#define PREROLL_SAMPLES (BOARD_AUDIO_SAMPLE_RATE * 8 / 10)
#define TALK_BIT BIT0
#define WAKE_BIT BIT1
#define DROP_BIT BIT2
#define FOLLOW_BIT BIT3
#define TEXT_BIT BIT4
#define TURN_BITS (TALK_BIT | WAKE_BIT | DROP_BIT | FOLLOW_BIT)

static EventGroupHandle_t s_events;
static int16_t *s_mic;
static int s_mic_count;
static int16_t *s_mic_hold;
static int s_mic_hold_count;
static bool s_had_session;
static face_state_t s_reply_face = FACE_IDLE;
// Garde le début de la réponse, le temps de confirmer que l'utilisateur parle vraiment.
static int16_t *s_preroll;
static int s_preroll_count;
static bool s_turn_open;
static volatile int64_t s_error_until_us;
// La lecture NVS coupe le cache flash. Les tâches dont la pile est en PSRAM
// ne doivent donc pas appeler voice_can_talk() : elles lisent ce drapeau.
static volatile bool s_can_talk;
static char s_question[VOICE_QUESTION_MAX + 1];
// Une réponse à une question écrite ne rouvre pas le micro : la personne est devant son clavier.
static volatile bool s_typed;

static void show_face(face_state_t state)
{
    if (lvgl_port_lock(200)) {
        face_set_state(state);
        lvgl_port_unlock();
    }
}

static void show_banner(const char *title, const char *detail)
{
    if (lvgl_port_lock(200)) {
        face_set_banner(title, detail);
        lvgl_port_unlock();
    }
}

static void show_error(const char *title, const char *detail)
{
    show_face(FACE_ERROR);
    show_banner(title, detail);
    // L'erreur bloque la veille et le regard : elle doit s'effacer toute seule.
    s_error_until_us = esp_timer_get_time() + 4000000;
}

static void clear_error(void)
{
    if (s_error_until_us == 0 || esp_timer_get_time() < s_error_until_us) {
        return;
    }
    s_error_until_us = 0;
    if (lvgl_port_lock(200)) {
        if (face_get_state() == FACE_ERROR) {
            face_set_state(FACE_IDLE);
            face_set_banner(NULL, NULL);
        }
        lvgl_port_unlock();
    }
}

static void arm_follow_up(void)
{
    // Le haut-parleur vient de se taire : on rouvre le micro pour la réponse de l'utilisateur.
    if (playback_active() || !s_can_talk || (xEventGroupGetBits(s_events) & TALK_BIT) != 0) {
        return;
    }
    xEventGroupSetBits(s_events, FOLLOW_BIT | TALK_BIT);
}

static void reply_over(void)
{
    // Pas d'humeur avant l'écoute de la suite : elle faisait clignoter l'écran.
    // Micro coupé à la demande : pas d'écoute de la suite non plus.
    const bool typed = s_typed;
    s_typed = false;
    if (s_can_talk && gemini_ready() && wake_enabled() && !typed) {
        arm_follow_up();
    } else {
        presence_show_mood(s_reply_face);
    }
    s_reply_face = FACE_IDLE;
}

static void on_audio(uint32_t generation, const int16_t *samples, int count)
{
    if (!playback_push(generation, samples, count)) {
        return;
    }
    // Sous le verrou d'affichage, une interruption au toucher ne peut plus se glisser.
    if (lvgl_port_lock(200)) {
        if (generation == playback_generation()) {
            face_set_state(FACE_SPEAKING);
            face_set_banner(NULL, NULL);
        }
        lvgl_port_unlock();
    }
}

static void on_turn_complete(void)
{
    if (playback_active()) {
        playback_finish();
    } else {
        // Une réponse sans audio ne doit pas laisser le visage en réflexion.
        reply_over();
    }
}

static void on_mood(face_state_t mood)
{
    s_reply_face = mood;
}

// La recherche chez Hermes peut durer une minute : l'écran dit pourquoi Nova patiente.
static void assistant_quiet(void)
{
    if (gemini_reply_pending()) {
        show_face(FACE_THINKING);
    }
}

static void on_assistant(bool busy)
{
    // « Je regarde » finit d'être dit, puis le visage repasse en réflexion.
    if (busy) {
        playback_hold(assistant_quiet);
    } else {
        playback_resume();
    }
    show_banner(busy ? "Hermes" : NULL, busy ? "Je regarde..." : NULL);
}

static void on_failed(void)
{
    if (playback_active()) {
        // On joue ce qui est déjà arrivé, puis le micro revient.
        playback_finish();
    } else {
        show_error("Gemini injoignable", "Réessaie dans un instant");
    }
}

static void flush_mic(void)
{
    if (s_mic_count > 0) {
        gemini_send_audio(s_mic, s_mic_count);
        s_mic_count = 0;
    }
}

static void queue_mic(const int16_t *samples, int count)
{
    int i = 0;
    while (i < count) {
        const int room = MIC_SAMPLES - s_mic_count;
        const int take = (count - i) < room ? (count - i) : room;
        memcpy(s_mic + s_mic_count, samples + i, (size_t)take * sizeof(int16_t));
        s_mic_count += take;
        i += take;
        if (s_mic_count == MIC_SAMPLES) {
            flush_mic();
        }
    }
}

static void hold_mic(const int16_t *samples, int count)
{
    if (s_mic_hold == NULL || count <= 0) {
        return;
    }
    if (s_mic_hold_count + count > MIC_HOLD_SAMPLES) {
        const int drop = s_mic_hold_count + count - MIC_HOLD_SAMPLES;
        memmove(s_mic_hold, s_mic_hold + drop, (size_t)(s_mic_hold_count - drop) * sizeof(int16_t));
        s_mic_hold_count -= drop;
    }
    memcpy(s_mic_hold + s_mic_hold_count, samples, (size_t)count * sizeof(int16_t));
    s_mic_hold_count += count;
}

static void flush_hold(void)
{
    if (s_mic_hold_count > 0) {
        queue_mic(s_mic_hold, s_mic_hold_count);
        s_mic_hold_count = 0;
    }
}

// Niveau sonore sans la composante continue : le micro dérive de plusieurs milliers,
// même en silence, et le pic brut prenait cette dérive pour de la parole.
static int chunk_level(const int16_t *samples, int count)
{
    int32_t sum = 0;
    for (int i = 0; i < count; i++) {
        sum += samples[i];
    }
    const int32_t mean = sum / count;
    int32_t deviation = 0;
    for (int i = 0; i < count; i++) {
        deviation += samples[i] > mean ? samples[i] - mean : mean - samples[i];
    }
    return (int)(deviation / count);
}

// Plancher : le bruit estimé suit les instants les plus calmes, le seuil tombait sous le bruit
// ordinaire de la pièce (mesuré à 340) et la phrase ne se terminait pas. Parole : 580 à 2500.
#define SPEECH_MIN_THRESHOLD 400

static int speech_threshold(int noise)
{
    const int threshold = noise * 2 + 150;
    return prefs_mic_scale(threshold > SPEECH_MIN_THRESHOLD ? threshold : SPEECH_MIN_THRESHOLD, settings_prefs()->mic_level);
}

// Le bruit de la pièce reste souvent au-dessus d'un seuil fixé sur les instants calmes, et la phrase
// ne finissait qu'à la coupure des 15 s. Le silence se juge donc aussi par rapport à la voix entendue.
static int end_threshold(int noise, int voice_level)
{
    const int base = speech_threshold(noise);
    return voice_level / 3 > base ? voice_level / 3 : base;
}

static void begin_wake_turn(void)
{
    if (playback_active() || !voice_can_talk()) {
        if (!voice_can_talk()) {
            show_banner("Voix indisponible", "Wi-Fi et clé Gemini requis");
        }
        return;
    }
    // Redire « Hey Nova » pendant la réflexion abandonne la question précédente.
    voice_interrupt();
    if (lvgl_port_lock(100)) {
        face_note_activity();
        face_set_state(FACE_LISTENING);
        lvgl_port_unlock();
    }
    xEventGroupSetBits(s_events, WAKE_BIT | TALK_BIT);
}

static void abort_turn(void)
{
    audio_set_input(wake_ready());
    s_mic_count = 0;
    s_mic_hold_count = 0;
    xEventGroupClearBits(s_events, TURN_BITS);
    show_error("Gemini injoignable", "Réessaie dans un instant");
}

static void capture_task(void *arg)
{
    (void)arg;
    int16_t samples[256];
    bool capturing = false;
    bool wake_turn = false;
    bool heard_speech = false;
    int noise = 150;
    int64_t turn_started_us = 0;
    int64_t last_voice_us = 0;
    int voice_level = 0;
    int recent_level = 0;
    int loud_chunks = 0;
    int speech_chunks = 0;
    int64_t last_loud_us = 0;
    while (true) {
        clear_error();
        // Une réponse qui ne vient pas ne doit pas laisser le visage en réflexion.
        if (!playback_active() && gemini_reply_stalled()) {
            gemini_cancel_reply();
            show_error("Pas de réponse", "Réessaie dans un instant");
        }

        // Parler passe avant le petit son en cours.
        if ((xEventGroupGetBits(s_events) & TALK_BIT) != 0) {
            sound_stop();
        }

        // Pendant la réponse ou un son, le micro reste coupé : les deux ne marchent pas ensemble.
        if (playback_active() || sound_active()) {
            audio_set_input(false);
            // Le détecteur doit continuer à recevoir des trames, même silencieuses.
            if (wake_ready()) {
                int16_t silence[256] = {0};
                wake_feed(silence, 256);
            }
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

        const EventBits_t bits = xEventGroupGetBits(s_events);
        const bool talking = (bits & TALK_BIT) != 0;

        if (!talking && !capturing) {
            if (!wake_ready()) {
                vTaskDelay(pdMS_TO_TICKS(40));
                continue;
            }
            if (!wake_enabled()) {
                audio_set_input(false);
                // Le détecteur doit continuer à recevoir des trames, même silencieuses.
                int16_t silence[256] = {0};
                wake_feed(silence, 256);
                wake_take();
                vTaskDelay(pdMS_TO_TICKS(20));
                continue;
            }
            audio_set_input(true);
            const int got = audio_read(samples, 256);
            if (got > 0) {
                static bool logged_feed;
                const int level = chunk_level(samples, got);
                if (level < noise) {
                    noise = level;
                } else {
                    noise += (level - noise) / 24;
                }
                wake_feed(samples, got);
                if (!logged_feed) {
                    logged_feed = true;
                    ESP_LOGI(TAG, "micro en écoute");
                }
            }
            if (wake_take()) {
                begin_wake_turn();
            }
            continue;
        }

        if (talking && !capturing) {
            if (!voice_can_talk()) {
                show_banner("Voix indisponible", "Wi-Fi et clé Gemini requis");
                xEventGroupClearBits(s_events, TURN_BITS);
                vTaskDelay(pdMS_TO_TICKS(40));
                continue;
            }
            // Le micro part tout de suite. La session s'ouvre à côté, sinon
            // Hey Nova affichait l'écoute pendant que la parole n'était pas prise.
            // Le haut-parleur et le micro ne travaillent pas ensemble sur cette carte.
            audio_set_output(false);
            audio_set_input(true);
            show_banner(NULL, NULL);
            s_reply_face = FACE_IDLE;
            capturing = true;
            s_mic_count = 0;
            s_mic_hold_count = 0;
            gemini_audio_reset();
            s_error_until_us = 0;
            s_preroll_count = 0;
            s_turn_open = false;
            s_had_session = gemini_ready();
            const EventBits_t started = xEventGroupGetBits(s_events);
            s_typed = false;
            // Hey Nova et la suite d'une réponse se terminent pareil : un silence clôt la phrase.
            wake_turn = (started & (WAKE_BIT | FOLLOW_BIT)) != 0;
            if ((started & FOLLOW_BIT) != 0) {
                show_face(FACE_LISTENING);
                ESP_LOGI(TAG, "écoute la suite");
                // Le haut-parleur vient de s'arrêter et le micro de se rallumer : les deux font un
                // bruit fort, pris pour de la parole. Il faut lire pour le jeter : attendre sans lire
                // le laissait dans les tampons.
                int16_t discard[256];
                const int64_t drain_until_us = esp_timer_get_time() + FOLLOW_DRAIN_US;
                while (esp_timer_get_time() < drain_until_us) {
                    const int got = audio_read(discard, 256);
                    if (got <= 0) {
                        vTaskDelay(pdMS_TO_TICKS(10));
                    }
                }
            } else if (gemini_ready()) {
                // La détection d'activité est manuelle : le tour commence ici.
                gemini_activity_start();
                s_turn_open = true;
            }
            heard_speech = false;
            voice_level = 0;
            recent_level = 0;
            loud_chunks = 0;
            speech_chunks = 0;
            last_loud_us = 0;
            s_preroll_count = 0;
            turn_started_us = esp_timer_get_time();
            last_voice_us = turn_started_us;
        }

        if (capturing && talking && s_had_session && !gemini_ready()) {
            // La liaison est tombée pendant la question : le visage ne doit pas rester en écoute.
            capturing = false;
            wake_turn = false;
            abort_turn();
            continue;
        }

        if (capturing && talking) {
            // audio_read ne rend que 256 échantillons à la fois.
            const int got = audio_read(samples, 256);
            const bool follow = (xEventGroupGetBits(s_events) & FOLLOW_BIT) != 0;
            if (gemini_ready()) {
                s_had_session = true;
                if (!s_turn_open && !(follow && !heard_speech)) {
                    gemini_activity_start();
                    s_turn_open = true;
                }
                if (s_turn_open) {
                    flush_hold();
                }
            } else if ((esp_timer_get_time() - turn_started_us) > 8000000) {
                capturing = false;
                wake_turn = false;
                abort_turn();
                continue;
            }
            if (got > 0) {
                if (follow && !heard_speech) {
                    // Tant que personne ne parle, on ne prévient pas le serveur.
                    // Sinon une fin de tour vide relance une réponse, et Hey Nova ne revient plus.
                    const int keep = PREROLL_SAMPLES;
                    if (s_preroll_count + got > keep) {
                        const int drop = s_preroll_count + got - keep;
                        memmove(s_preroll, s_preroll + drop, (size_t)(s_preroll_count - drop) * sizeof(int16_t));
                        s_preroll_count -= drop;
                    }
                    memcpy(s_preroll + s_preroll_count, samples, (size_t)got * sizeof(int16_t));
                    s_preroll_count += got;
                } else if (!gemini_ready() || !s_turn_open) {
                    hold_mic(samples, got);
                } else {
                    queue_mic(samples, got);
                }
            }
            if (wake_turn) {
                const int64_t now = esp_timer_get_time();
                if (got > 0) {
                    const int level = chunk_level(samples, got);
                    recent_level += (level - recent_level) / 32;
                    // Trois morceaux de suite, environ 30 ms : un claquement isolé ne prolonge pas la phrase.
                    loud_chunks = level > end_threshold(noise, voice_level) ? loud_chunks + 1 : 0;
                    bool speaking = loud_chunks >= 3;
                    if (follow && !heard_speech) {
                        if (speaking && level > prefs_mic_scale(FOLLOW_MIN_LEVEL, settings_prefs()->mic_level)) {
                            speech_chunks = now - last_loud_us > FOLLOW_GAP_US ? 1 : speech_chunks + 1;
                            last_loud_us = now;
                        }
                        speaking = speech_chunks >= FOLLOW_MIN_CHUNKS;
                    }
                    if (speaking) {
                        voice_level += (level - voice_level) / 16;
                        if (!heard_speech && follow) {
                            voice_level = level;
                            if (gemini_ready() && !s_turn_open) {
                                gemini_activity_start();
                                s_turn_open = true;
                            }
                            if (s_preroll_count > 0) {
                                if (gemini_ready() && s_turn_open) {
                                    queue_mic(s_preroll, s_preroll_count);
                                } else {
                                    hold_mic(s_preroll, s_preroll_count);
                                }
                                s_preroll_count = 0;
                            }
                        }
                        heard_speech = true;
                        last_voice_us = now;
                    }
                }
                const int64_t age = now - turn_started_us;
                // Après Hey Nova, on laisse le temps de parler, puis un silence termine la phrase.
                // Pour une réponse, le silence d'attente est un peu plus long.
                const prefs_t *prefs = settings_prefs();
                const int64_t wait_us = (follow ? prefs->follow_s : prefs->wait_s) * 1000000LL;
                const bool was_talking = (xEventGroupGetBits(s_events) & TALK_BIT) != 0;
                if (heard_speech && age > 700000 && (now - last_voice_us) > prefs->silence_ms * 1000LL) {
                    xEventGroupClearBits(s_events, TALK_BIT);
                } else if (!heard_speech && age > wait_us) {
                    xEventGroupSetBits(s_events, DROP_BIT);
                    xEventGroupClearBits(s_events, TALK_BIT);
                } else if (age > prefs->question_s * 1000000LL) {
                    xEventGroupClearBits(s_events, TALK_BIT);
                }
                // Une ligne par question, pour régler la détection sur des mesures.
                if (was_talking && (xEventGroupGetBits(s_events) & TALK_BIT) == 0) {
                    ESP_LOGI(TAG, "fin d'écoute après %d ms, parole %d, seuil %d, voix %d, fin %d",
                             (int)(age / 1000), heard_speech, end_threshold(noise, voice_level),
                             voice_level, recent_level);
                }
            }
            if (got <= 0) {
                vTaskDelay(pdMS_TO_TICKS(10));
            }
            continue;
        }

        if (capturing && !talking) {
            const bool drop = (xEventGroupGetBits(s_events) & DROP_BIT) != 0;
            // La phrase peut finir avant Gemini : on garde le micro jusqu'à la session.
            if (!drop && !gemini_ready()) {
                if ((esp_timer_get_time() - turn_started_us) > 8000000) {
                    capturing = false;
                    wake_turn = false;
                    abort_turn();
                } else {
                    const int got = audio_read(samples, 256);
                    if (got > 0) {
                        hold_mic(samples, got);
                    }
                }
                continue;
            }
            audio_set_input(wake_ready());
            if (drop) {
                s_mic_count = 0;
                s_mic_hold_count = 0;
                s_preroll_count = 0;
                // Un tour jamais ouvert ne doit pas être terminé : le serveur répondrait quand même.
                if (s_turn_open) {
                    gemini_activity_end();
                    // Le serveur répondra quand même à ce tour vide : on ne le jouera pas.
                    gemini_cancel_reply();
                    s_turn_open = false;
                }
                show_face(FACE_IDLE);
                ESP_LOGI(TAG, "retour à Hey Nova");
            } else {
                // Le dernier morceau doit partir avant la fin du tour.
                if (!s_turn_open) {
                    gemini_activity_start();
                }
                flush_hold();
                flush_mic();
                gemini_activity_end();
                s_turn_open = false;
                show_face(FACE_THINKING);
            }
            capturing = false;
            wake_turn = false;
            xEventGroupClearBits(s_events, WAKE_BIT | FOLLOW_BIT | DROP_BIT);
        }

        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

// Depuis link_task : l'ouverture de la session lit la clé en NVS.
static void ask_typed_question(void)
{
    voice_interrupt();
    s_typed = true;
    s_reply_face = FACE_IDLE;
    s_error_until_us = 0;
    if (lvgl_port_lock(200)) {
        face_note_activity();
        face_set_state(FACE_THINKING);
        face_set_banner(NULL, NULL);
        lvgl_port_unlock();
    }
    if ((!gemini_ready() && !gemini_open()) || !gemini_send_question(s_question)) {
        s_typed = false;
        show_error("Gemini injoignable", "Réessaie dans un instant");
    }
}

static void link_task(void *arg)
{
    (void)arg;
    int refresh = 0;
    int saved_volume = audio_get_volume();
    int last_volume = saved_volume;
    int stable = 0;
    while (true) {
        // La lecture NVS coupe le cache flash : on ne la refait pas à chaque tour court.
        if (refresh <= 0) {
            s_can_talk = voice_can_talk();
            refresh = 15;
        }
        refresh--;
        // Une voix changée ne prend effet qu'à l'ouverture d'une session.
        if (gemini_is_open() && (!s_can_talk || !net_is_online() || (gemini_voice_stale() && !playback_active()))) {
            gemini_close();
        }
        // La session s'ouvre dès le début de l'écoute, pendant que le micro enregistre déjà.
        if (s_can_talk && net_is_online() && !gemini_ready() && (xEventGroupGetBits(s_events) & TALK_BIT) != 0) {
            gemini_open();
        }
        if ((xEventGroupClearBits(s_events, TEXT_BIT) & TEXT_BIT) != 0) {
            ask_typed_question();
        }
        // Le volume n'est écrit qu'une fois le doigt arrêté, pour ménager la flash.
        const int volume = audio_get_volume();
        stable = volume == last_volume ? stable + 1 : 0;
        last_volume = volume;
        if (volume != saved_volume && stable >= 15) {
            settings_save_volume((uint8_t)volume);
            saved_volume = volume;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

bool voice_can_talk(void)
{
    return net_is_online() && settings_has_gemini();
}

bool voice_ask_text(const char *text)
{
    if (s_events == NULL || !s_can_talk || (xEventGroupGetBits(s_events) & (TALK_BIT | TEXT_BIT)) != 0) {
        return false;
    }
    strlcpy(s_question, text, sizeof(s_question));
    xEventGroupSetBits(s_events, TEXT_BIT);
    return true;
}

bool voice_interrupt(void)
{
    if (s_events == NULL || (!playback_active() && !gemini_reply_pending())) {
        return false;
    }
    // Annulation avant vidage : un bloc en cours de décodage ne doit pas relancer le son.
    gemini_cancel_reply();
    playback_abort();
    s_reply_face = FACE_IDLE;
    return true;
}

void voice_set_talking(bool talking)
{
    if (s_events == NULL) {
        return;
    }
    if (talking) {
        // Maintenir pendant une réponse la coupe et écoute aussitôt.
        voice_interrupt();
        xEventGroupSetBits(s_events, TALK_BIT);
    } else {
        xEventGroupClearBits(s_events, TALK_BIT);
    }
}

esp_err_t voice_start(void)
{
    static const gemini_events_t events = {
        .audio = on_audio,
        .turn_complete = on_turn_complete,
        .mood = on_mood,
        .failed = on_failed,
        .assistant = on_assistant,
    };
    s_events = xEventGroupCreate();
    s_mic = heap_caps_malloc(MIC_SAMPLES * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_mic_hold = heap_caps_malloc(MIC_HOLD_SAMPLES * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_preroll = heap_caps_malloc(PREROLL_SAMPLES * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_events == NULL || s_mic == NULL || s_mic_hold == NULL || s_preroll == NULL ||
        gemini_init(&events) != ESP_OK || playback_start(reply_over) != ESP_OK) {
        return ESP_ERR_NO_MEM;
    }
    s_can_talk = voice_can_talk();

    // Capture et liaison lisent la NVS : leur pile reste en RAM interne.
    if (xTaskCreate(capture_task, "voice_cap", 8192, NULL, 6, NULL) != pdPASS ||
        xTaskCreate(link_task, "voice_link", 6144, NULL, 4, NULL) != pdPASS) {
        ESP_LOGE(TAG, "tâches voix impossibles, RAM interne %u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
