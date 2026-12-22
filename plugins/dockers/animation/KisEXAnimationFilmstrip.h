// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef KISEXANIMATIONFILMSTRIP_H
#define KISEXANIMATIONFILMSTRIP_H

#include <QWidget>

class KisAnimTimelineFramesModel;
class QLabel;
class QListView;
class QToolButton;

class KisEXAnimationFilmstrip final : public QWidget
{
    Q_OBJECT
public:
    explicit KisEXAnimationFilmstrip(KisAnimTimelineFramesModel *source, QWidget *parent = nullptr);
    void setCurrentFrame(int frame);
    void setPlaybackRunning(bool playing);

Q_SIGNALS:
    void seekRequested(int frame);
    void playbackRequested();

protected:
    void showEvent(QShowEvent *event) override;

private:
    class Frames;
    void refresh();
    void changePage(int page);
    int nextBlankFrame() const;
    void addBlankFrame();
    void updateControls();
    Frames *m_model;
    QListView *m_view;
    QLabel *m_layer;
    QToolButton *m_play;
    QToolButton *m_add;
    QToolButton *m_previous;
    QToolButton *m_next;
    int m_frame {-1};
    bool m_playing {false};
    bool m_syncingSelection {false};
};

#endif
