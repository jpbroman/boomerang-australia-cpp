#include "gui_app.hpp"

#include "client_session.hpp"
#include "client_ui.hpp"
#include "gui_cards.hpp"
#include "gui_prompt.hpp"

#include <gtk/gtk.h>

#include <sys/socket.h>

#include <algorithm>
#include <atomic>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using PostJob = std::function<void()>;

constexpr int minCardAreaWidth = 200;

class GuiUi;

void drawCards(GtkDrawingArea*, cairo_t*, int, int, gpointer);
void onActionClicked(GtkButton*, gpointer data);
void onCardPressed(GtkGestureClick*, int, double, double, gpointer);
void onCardMotion(GtkEventControllerMotion*, double, double, gpointer);
void onCardLeave(GtkEventControllerMotion*, gpointer);
void onEntryActivate(GtkEntry*, gpointer data);
void onSendClicked(GtkButton*, gpointer data);
void onQuitClicked(GtkButton*, gpointer data);
gboolean onCloseRequest(GtkWindow*, gpointer data);
void onShutdown(GApplication*, gpointer data);

// g_idle_add is thread-safe, so worker-thread callers can marshal jobs here.
void post(PostJob job) {
    g_idle_add(+[](gpointer data) -> gboolean {
        auto* job = static_cast<PostJob*>(data);
        (*job)();
        delete job;
        return G_SOURCE_REMOVE;
    }, new PostJob(std::move(job)));
}

std::string shorten(const std::string& text, std::size_t limit) {
    if (text.size() <= limit) {
        return text;
    }
    return text.substr(0, limit - 3) + "...";
}

struct ButtonContext {
    GuiUi* ui;
    std::string value;
};

class GuiUi final : public ClientUi, public std::enable_shared_from_this<GuiUi> {
public:
    explicit GuiUi(Socket server) : server_(std::move(server)) {}

    void show(const std::string& message) override;
    std::string ask(const std::string& prompt) override;
    void finished() override;

    const std::vector<CardOption>& cards() const { return cards_; }
    std::vector<card_layout::Hit>& cardHits() { return cardHits_; }

    void buildUi(GtkApplication* app);
    void startSession();
    void requestQuit();
    void joinWorker() {
        if (worker_.joinable()) {
            worker_.join();
        }
    }
    bool sessionDone() const { return done_.load(); }
    int result() const { return result_; }

    void renderPrompt(const std::string& prompt);
    void clearActions();
    void addAction(const std::string& label, const std::string& value);
    void setAnswer(const std::string& value);
    void selectCardAt(double x, double y);
    void updateCardCursor(double x, double y);
    void syncCardAreaHeight(int width);
    void cancel();
    void shutdownSocket();

    Socket server_;
    GtkApplication* app_{nullptr};
    GtkWidget* window_{nullptr};
    GtkWidget* cardArea_{nullptr};
    GtkWidget* actions_{nullptr};
    GtkWidget* entry_{nullptr};
    GtkWidget* status_{nullptr};
    GtkWidget* logView_{nullptr};
    GtkTextBuffer* logBuffer_{nullptr};
    std::vector<CardOption> cards_;
    std::vector<card_layout::Hit> cardHits_;
    std::vector<std::unique_ptr<ButtonContext>> buttonContexts_;
    int cardAreaHeight_{-1};
    bool cardsSelectable_{false};
    std::mutex mutex_;
    std::shared_ptr<std::promise<std::string>> pending_;
    std::atomic<bool> cancelled_{false};
    std::atomic<bool> done_{false};
    std::thread worker_;
    int result_{1};
};

void drawCards(GtkDrawingArea*, cairo_t* cr, int width, int, gpointer data) {
    auto* self = static_cast<GuiUi*>(data);
    self->cardHits().clear();

    cairo_set_source_rgb(cr, 0.94, 0.95, 0.97);
    cairo_paint(cr);
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);

    const auto& cards = self->cards();
    if (cards.empty()) {
        cairo_set_source_rgb(cr, 0.35, 0.38, 0.42);
        cairo_set_font_size(cr, 14);
        cairo_move_to(cr, 14, 28);
        cairo_show_text(cr, "Your cards are shown here when you need to choose one.");
        self->syncCardAreaHeight(width);
        return;
    }

    const int columns = card_layout::columnsForWidth(width);
    double x = card_layout::margin;
    double y = card_layout::margin;
    for (std::size_t i = 0; i < cards.size(); ++i) {
        if (i > 0 && i % static_cast<std::size_t>(columns) == 0) {
            x = card_layout::margin;
            y += card_layout::cardHeight + card_layout::cardGap;
        }

        const auto& card = cards[i];
        cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
        cairo_rectangle(cr, x, y, card_layout::cardWidth, card_layout::cardHeight);
        cairo_fill(cr);
        cairo_set_source_rgb(cr, 0.12, 0.25, 0.45);
        cairo_set_line_width(cr, 2.0);
        cairo_rectangle(cr, x, y, card_layout::cardWidth, card_layout::cardHeight);
        cairo_stroke(cr);

        cairo_set_source_rgb(cr, 0.08, 0.10, 0.14);
        cairo_set_font_size(cr, 30);
        cairo_move_to(cr, x + 12.0, y + 38.0);
        const std::string site(1, card.site);
        cairo_show_text(cr, site.c_str());

        cairo_set_font_size(cr, 12);
        cairo_move_to(cr, x + 12.0, y + 62.0);
        const std::string name = shorten(card.name, 24);
        cairo_show_text(cr, name.c_str());

        std::size_t start = 0;
        double lineY = y + 86.0;
        while (start < card.detail.size() && lineY < y + card_layout::cardHeight - 8.0) {
            const auto end = card.detail.find(" | ", start);
            const std::string line = shorten(
                card.detail.substr(start, end == std::string::npos ? end : end - start), 25);
            cairo_set_source_rgb(cr, 0.30, 0.33, 0.38);
            cairo_move_to(cr, x + 12.0, lineY);
            cairo_show_text(cr, line.c_str());
            if (end == std::string::npos) {
                break;
            }
            start = end + 3;
            lineY += 18.0;
        }

        self->cardHits().push_back(
            {card.site, x, y, card_layout::cardWidth, card_layout::cardHeight});
        x += card_layout::cardWidth + card_layout::cardGap;
    }

    self->syncCardAreaHeight(width);
}

void GuiUi::buildUi(GtkApplication* app) {
    app_ = app;
    window_ = gtk_application_window_new(app);
    gtk_window_set_title(GTK_WINDOW(window_), "Boomerang Australia");
    gtk_window_set_default_size(GTK_WINDOW(window_), 760, 760);

    auto* mainBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_window_set_child(GTK_WINDOW(window_), mainBox);
    gtk_widget_set_margin_start(mainBox, 12);
    gtk_widget_set_margin_end(mainBox, 12);
    gtk_widget_set_margin_top(mainBox, 12);
    gtk_widget_set_margin_bottom(mainBox, 12);

    status_ = gtk_label_new("Waiting for the game to start...");
    gtk_label_set_xalign(GTK_LABEL(status_), 0.0F);
    gtk_box_append(GTK_BOX(mainBox), status_);

    auto* logScroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(logScroll), 170);
    gtk_widget_set_vexpand(logScroll, TRUE);
    logView_ = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(logView_), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(logView_), GTK_WRAP_WORD);
    logBuffer_ = gtk_text_view_get_buffer(GTK_TEXT_VIEW(logView_));
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(logScroll), logView_);
    gtk_box_append(GTK_BOX(mainBox), logScroll);

    cardArea_ = gtk_drawing_area_new();
    gtk_widget_set_hexpand(cardArea_, TRUE);
    gtk_widget_set_halign(cardArea_, GTK_ALIGN_FILL);
    gtk_widget_set_size_request(cardArea_, minCardAreaWidth, 220);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(cardArea_), drawCards, this, nullptr);

    auto* click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_PRIMARY);
    g_signal_connect(click, "pressed", G_CALLBACK(onCardPressed), this);
    gtk_widget_add_controller(cardArea_, GTK_EVENT_CONTROLLER(click));

    auto* motion = gtk_event_controller_motion_new();
    g_signal_connect(motion, "motion", G_CALLBACK(onCardMotion), this);
    g_signal_connect(motion, "leave", G_CALLBACK(onCardLeave), this);
    gtk_widget_add_controller(cardArea_, GTK_EVENT_CONTROLLER(motion));

    auto* cardScroll = gtk_scrolled_window_new();
    gtk_widget_set_hexpand(cardScroll, TRUE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(cardScroll), GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(cardScroll), 220);
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(cardScroll), 420);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(cardScroll), cardArea_);
    gtk_box_append(GTK_BOX(mainBox), cardScroll);

    actions_ = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(actions_), GTK_SELECTION_NONE);
    gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(actions_), 2);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(actions_), 6);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(actions_), 6);
    gtk_box_append(GTK_BOX(mainBox), actions_);

    auto* bottom = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    entry_ = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(entry_), "Or type an answer and press Enter");
    gtk_widget_set_hexpand(entry_, TRUE);
    g_signal_connect(entry_, "activate", G_CALLBACK(onEntryActivate), this);
    gtk_box_append(GTK_BOX(bottom), entry_);

    auto* send = gtk_button_new_with_label("Send");
    g_signal_connect(send, "clicked", G_CALLBACK(onSendClicked), this);
    gtk_box_append(GTK_BOX(bottom), send);

    auto* quit = gtk_button_new_with_label("Quit");
    g_signal_connect(quit, "clicked", G_CALLBACK(onQuitClicked), this);
    gtk_box_append(GTK_BOX(bottom), quit);
    gtk_box_append(GTK_BOX(mainBox), bottom);

    g_signal_connect(window_, "close-request", G_CALLBACK(onCloseRequest), this);
    g_signal_connect(app, "shutdown", G_CALLBACK(onShutdown), this);

    gtk_application_add_window(app, GTK_WINDOW(window_));
    gtk_window_present(GTK_WINDOW(window_));
}

void GuiUi::clearActions() {
    for (auto* child = gtk_widget_get_first_child(actions_); child;) {
        auto* next = gtk_widget_get_next_sibling(child);
        gtk_flow_box_remove(GTK_FLOW_BOX(actions_), child);
        child = next;
    }
    buttonContexts_.clear();
}

void GuiUi::addAction(const std::string& label, const std::string& value) {
    auto* button = gtk_button_new_with_label(shorten(label, 44).c_str());
    auto context = std::make_unique<ButtonContext>(ButtonContext{this, value});
    g_signal_connect(button, "clicked", G_CALLBACK(onActionClicked), context.get());
    buttonContexts_.push_back(std::move(context));
    gtk_flow_box_append(GTK_FLOW_BOX(actions_), button);
}

void GuiUi::renderPrompt(const std::string& prompt) {
    clearActions();
    const ParsedPrompt parsed = parsePrompt(prompt);
    std::string status;

    cardsSelectable_ = false;
    if (parsed.kind == PromptKind::Cards) {
        cards_ = parsed.cards;
        cardsSelectable_ = true;
        for (const auto& card : parsed.cards) {
            addAction("[" + std::string(1, card.site) + "] " + card.name,
                      std::string(1, card.site));
        }
        status = "Choose a card (" + std::to_string(parsed.cards.size()) +
                 " choices) — click a card or a button";
    } else if (parsed.kind == PromptKind::Numbers) {
        cards_.clear();
        for (const auto& button : parsed.buttons) {
            addAction(button.label, button.value);
        }
        status = "Choose an activity number";
    } else {
        cards_.clear();
        status = "Type an answer in the box below";
    }

    cardHits_.clear();
    gtk_widget_queue_draw(cardArea_);
    gtk_label_set_text(GTK_LABEL(status_), status.c_str());
    gtk_widget_grab_focus(entry_);
}

void GuiUi::setAnswer(const std::string& value) {
    std::shared_ptr<std::promise<std::string>> promise;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        promise = std::move(pending_);
    }
    if (promise) {
        promise->set_value(value);
        cardsSelectable_ = false;
    }
    gtk_editable_set_text(GTK_EDITABLE(entry_), "");
}

void GuiUi::selectCardAt(double x, double y) {
    if (!cardsSelectable_) {
        return;
    }
    if (const card_layout::Hit* hit = card_layout::hitTest(cardHits_, x, y)) {
        setAnswer(std::string(1, hit->site));
    }
}

void GuiUi::updateCardCursor(double x, double y) {
    const bool overCard = cardsSelectable_ && card_layout::hitTest(cardHits_, x, y);
    gtk_widget_set_cursor_from_name(cardArea_, overCard ? "pointer" : nullptr);
}

void GuiUi::syncCardAreaHeight(int width) {
    const int height = card_layout::heightForCount(cards_.size(), width);
    if (height == cardAreaHeight_) {
        return;
    }
    cardAreaHeight_ = height;
    auto weak = weak_from_this();
    post([weak, height] {
        if (auto self = weak.lock(); self && self->cardArea_) {
            gtk_widget_set_size_request(self->cardArea_, minCardAreaWidth, height);
        }
    });
}

void GuiUi::shutdownSocket() {
    if (server_.fd() >= 0) {
        shutdown(server_.fd(), SHUT_RDWR);
    }
}

void GuiUi::cancel() {
    std::shared_ptr<std::promise<std::string>> promise;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        cancelled_.store(true);
        promise = std::move(pending_);
    }
    if (promise) {
        promise->set_value("");
    }
    shutdownSocket();
}

void GuiUi::show(const std::string& message) {
    auto weak = weak_from_this();
    post([weak, message] {
        if (auto self = weak.lock(); self && self->logBuffer_) {
            gtk_text_buffer_insert_at_cursor(self->logBuffer_, message.data(),
                                             static_cast<gint>(message.size()));
            GtkTextIter end;
            gtk_text_buffer_get_end_iter(self->logBuffer_, &end);
            gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(self->logView_), &end,
                                         0.0, FALSE, 0.0, 0.0);
        }
    });
}

std::string GuiUi::ask(const std::string& prompt) {
    auto promise = std::make_shared<std::promise<std::string>>();
    auto future = promise->get_future();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (cancelled_.load()) {
            throw std::runtime_error("GUI closed.");
        }
        pending_ = promise;
    }

    auto weak = weak_from_this();
    post([weak, prompt] {
        if (auto self = weak.lock()) {
            self->renderPrompt(prompt);
        }
    });

    std::string answer = future.get();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (cancelled_.load()) {
            throw std::runtime_error("GUI closed.");
        }
    }
    return answer;
}

void GuiUi::finished() {
    auto weak = weak_from_this();
    post([weak] {
        if (auto self = weak.lock()) {
            gtk_label_set_text(GTK_LABEL(self->status_), "Game finished.");
            self->show("Game finished. You can close the window.\n");
        }
    });
}

void GuiUi::startSession() {
    auto weak = weak_from_this();
    worker_ = std::thread([weak] {
        auto self = weak.lock();
        if (!self) {
            return;
        }
        try {
            self->result_ = runClientSession(self->server_, *self);
        } catch (const std::exception& error) {
            self->result_ = 1;
            self->show(std::string("Boomerang Australia: ") + error.what() + "\n");
        }
        self->done_.store(true);
        post([weak] {
            if (auto alive = weak.lock(); alive && alive->app_) {
                g_application_quit(G_APPLICATION(alive->app_));
            }
        });
    });
}

void GuiUi::requestQuit() {
    cancel();
    if (app_) {
        g_application_quit(G_APPLICATION(app_));
    }
}

void onActionClicked(GtkButton*, gpointer data) {
    auto* context = static_cast<ButtonContext*>(data);
    context->ui->setAnswer(context->value);
}

void onCardPressed(GtkGestureClick*, int, double x, double y, gpointer data) {
    static_cast<GuiUi*>(data)->selectCardAt(x, y);
}

void onCardMotion(GtkEventControllerMotion*, double x, double y, gpointer data) {
    static_cast<GuiUi*>(data)->updateCardCursor(x, y);
}

void onCardLeave(GtkEventControllerMotion*, gpointer data) {
    static_cast<GuiUi*>(data)->updateCardCursor(-1.0, -1.0);
}

void onEntryActivate(GtkEntry*, gpointer data) {
    auto* ui = static_cast<GuiUi*>(data);
    const char* text = gtk_editable_get_text(GTK_EDITABLE(ui->entry_));
    ui->setAnswer(text ? text : "");
}

void onSendClicked(GtkButton*, gpointer data) {
    onEntryActivate(nullptr, data);
}

void onQuitClicked(GtkButton*, gpointer data) {
    static_cast<GuiUi*>(data)->requestQuit();
}

gboolean onCloseRequest(GtkWindow*, gpointer data) {
    static_cast<GuiUi*>(data)->requestQuit();
    return TRUE;
}

void onShutdown(GApplication*, gpointer data) {
    static_cast<GuiUi*>(data)->cancel();
}

void onActivate(GtkApplication* app, gpointer data) {
    auto* ui = static_cast<GuiUi*>(data);
    ui->buildUi(app);
    ui->startSession();
}

} // namespace

int runGuiClient(Socket server) {
    auto ui = std::make_shared<GuiUi>(std::move(server));
    GtkApplication* app = gtk_application_new("se.ltu.boomerang.client", G_APPLICATION_FLAGS_NONE);
    g_signal_connect(app, "activate", G_CALLBACK(onActivate), ui.get());
    g_application_run(G_APPLICATION(app), 0, nullptr);

    if (!ui->sessionDone()) {
        ui->cancel();
    }
    ui->joinWorker();
    g_object_unref(app);
    return ui->result();
}
