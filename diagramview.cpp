/*
 * OpenHydroQual - Environmental Modeling Platform
 * Copyright (C) 2025 Arash Massoudieh
 * 
 * This file is part of OpenHydroQual.
 * 
 * OpenHydroQual is free software: you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 * 
 * If you use this file in a commercial product, you must purchase a
 * commercial license. Contact arash.massoudieh@enviroinformatics.co for details.
 */


#include "diagramview.h"
#ifdef GIFMOD_APP
#include "gifmodui.h"
#endif
#include "mainwindow.h"
#include "node.h"
#include "edge.h"
#include "QMouseEvent"
#include "QDebug"
#include "QMenu"
#include "QStatusBar"
#include "QRandomGenerator"
#include <QKeyEvent>
#include <QFileInfo>


DiagramView::DiagramView(QWidget* parent, MainWindow *_mainwindow) : QGraphicsView(parent)
{
    mainwindow = _mainwindow;
    MainGraphicsScene = new QGraphicsScene(this);
    MainGraphicsScene->setItemIndexMethod(QGraphicsScene::NoIndex);
    MainGraphicsScene->setSceneRect(0, 0, 2000, 2000);
    setScene(MainGraphicsScene);
    setCacheMode(CacheBackground);
    setViewportUpdateMode(BoundingRectViewportUpdate);
    setRenderHint(QPainter::Antialiasing);
    setTransformationAnchor(AnchorUnderMouse);
    setMode(0);
    QObject::connect(MainGraphicsScene, SIGNAL(changed(const QList<QRectF>)), this, SLOT(sceneChanged()));
    setFocusPolicy(Qt::StrongFocus); // so Esc reaches keyPressEvent() while drawing
}

void DiagramView::setconnectfeature(QString cf)
{
    connect_feature = cf;

    // The pointer carries the icon of the link about to be drawn, so the armed tool is
    // visible where the user is actually looking instead of only on the toolbar.
    linkCursor = QCursor(Qt::CrossCursor);
    if (!cf.isEmpty() && mainwindow && mainwindow->GetSystem()->GetModel(cf.toStdString()))
    {
        QString iconfile = QString::fromStdString(
            mainwindow->GetSystem()->GetModel(cf.toStdString())->IconFileName());
        if (!iconfile.isEmpty())
        {
            QString iconpath = iconfile.contains("/")
                                   ? iconfile
                                   : mainwindow->resource_directory + "/Icons/" + iconfile;
            QPixmap icon(iconpath);
            if (!icon.isNull())
            {
                // Crosshair top-left, icon offset below it, so the hot spot stays exact.
                QPixmap cursorpixmap(40, 40);
                cursorpixmap.fill(Qt::transparent);
                QPainter painter(&cursorpixmap);
                painter.setRenderHint(QPainter::SmoothPixmapTransform);
                painter.drawPixmap(14, 14, icon.scaled(26, 26, Qt::KeepAspectRatio,
                                                       Qt::SmoothTransformation));
                painter.setPen(QPen(Qt::black, 1));
                painter.drawLine(0, 6, 12, 6);
                painter.drawLine(6, 0, 6, 12);
                painter.end();
                linkCursor = QCursor(cursorpixmap, 6, 6);
            }
        }
    }
    setModeCursor();
}

void DiagramView::PickNodeOrEdge(const QList<QGraphicsItem*> &items, Node *&node, Edge *&edge)
{
    node = nullptr;
    edge = nullptr;
    // Blocks win over links: a click on a block that happens to have a link crossing it
    // is nearly always aimed at the block, and link drawing needs the block anyway.
    for (QGraphicsItem *item : items)
        if (item->type() == Node::Type)
        {
            node = qgraphicsitem_cast<Node*>(item);
            return;
        }
    for (QGraphicsItem *item : items)
        if (item->type() == Edge::Type)
        {
            edge = qgraphicsitem_cast<Edge*>(item);
            return;
        }
}

void DiagramView::BeginLinkFrom(Node *source)
{
    if (!source) return;
    source->setFlag(QGraphicsItem::ItemIsMovable, false);
    Node1 = source;
    if (!tempRay)
    {
        tempRay = new Ray();
        MainGraphicsScene->addItem(tempRay);
    }
    setMode(Operation_Modes::Node1_selected);
    mainWindow()->ShowStatusHint(tr("%1 from '%2' - release over the target block.  Esc cancels.")
                                     .arg(connect_feature, source->Name()));
}

void DiagramView::CancelLinkDrawing(const QString &reason)
{
    if (tempRay)
    {
        MainGraphicsScene->removeItem(tempRay);
        delete tempRay;
        tempRay = nullptr;
    }
    if (Node1)
    {
        Node1->setFlag(QGraphicsItem::ItemIsMovable, true);
        Node1 = nullptr;
    }
    // The armed link type is deliberately kept: an accidental release on empty canvas
    // should not force the user back to the toolbar to pick the same link again.
    // setMode() rather than a bare assignment, so items get their movable/selectable
    // flags back - Node1_selected leaves everything unselectable.
    setMode(connect_feature.isEmpty() ? Operation_Modes::NormalMode
                                      : Operation_Modes::Draw_Connector);

    if (!reason.isEmpty())
        mainWindow()->ShowStatusHint(reason);
}

void DiagramView::mousePressEvent(QMouseEvent *event)
{
    if (RecreateGraphics)
    {
        mainWindow()->RecreateGraphicItemsFromSystem(false);
        RecreateGraphics = false;
        return;
    }
    if (mainWindow()->propModel())
        mainWindow()->resetPropModel();
    QList<QGraphicsItem*> nodeedges = items(event->pos());
    QList<Edge*> edgelist;
    QList<Node*> nodelist;

    Edge *edge=nullptr;
    Node *node=nullptr;
    PickNodeOrEdge(nodeedges, node, edge);

    if (!node && !edge && Operation_Mode!=Operation_Modes::Pan
        && Operation_Mode!=Operation_Modes::ZoomWindow
        && Operation_Mode!=Operation_Modes::Draw_Connector
        && Operation_Mode!=Operation_Modes::Node1_selected)
    {
        //qDebug()<<"Mode set to normal";
        setMode(Operation_Modes::NormalMode);
    }
    if (event->buttons() == Qt::LeftButton && Operation_Mode == Operation_Modes::ZoomWindow)
    {
        x_ini = mapToScene(event->pos()).x();
        y_ini = mapToScene(event->pos()).y();
        //qDebug()<<event->pos().x()<<","<<event->pos().y()<<","<<x_ini<<","<<y_ini;
    }
    if (event->buttons() == Qt::MiddleButton && Operation_Mode == Operation_Modes::NormalMode)
    {
        setMode(Operation_Modes::Pan);
        QMouseEvent *newEvent = new QMouseEvent(event->type(), event->localPos(), Qt::LeftButton, Qt::MouseButtons(1), event->modifiers());
        QGraphicsView::mousePressEvent(newEvent);
        delete newEvent;
        return;
    }
    QGraphicsView::mousePressEvent(event); //Call the ancestor

    // Starting a link used to live inside the NormalMode branch below, where the mode can
    // never be Draw_Connector - so the only way to begin a link was to hit the few pixels
    // of a block's border. Anywhere on the block works now.
    if (event->buttons() == Qt::LeftButton && Operation_Mode == Operation_Modes::Draw_Connector)
    {
        if (node && node->itemType == Object_Types::Block)
            BeginLinkFrom(node);
        else
            mainWindow()->ShowStatusHint(
                tr("%1: start the link on a block.  Esc cancels.").arg(connect_feature));
        return;
    }

    if (Operation_Mode == Operation_Modes::NormalMode)
    {
        setDragMode((node || edge) ? QGraphicsView::NoDrag : QGraphicsView::RubberBandDrag);

        if (node)
            if (node->itemType == Object_Types::Block)
            {
                int xx = mapToScene(event->pos()).x();	int yy = int(mapToScene(event->pos()).y());
                if (event->buttons() == Qt::LeftButton)
                {
                    if (event->modifiers() && Qt::ControlModifier) {
                        //node->setFlag(QGraphicsItem::ItemIsMovable, false);
                        //node->setSelected(true);
                    }
                    else if (node->corner(xx, yy)) {
                        setDragMode(QGraphicsView::NoDrag);
                        setMode(Operation_Modes::resizeNode);
                        resizenode = node;
                        resizecorner = node->corner(xx, yy);
                        node->setFlag(QGraphicsItem::ItemIsMovable, false);
                    }
                    else if (node->edge(xx, yy) && getselectedconnectfeature() != "") {
                        BeginLinkFrom(node);
                    }
                    else
                        node->setFlag(QGraphicsItem::ItemIsMovable, true);
                }
            }
        if (event->buttons() == Qt::RightButton && !node && !edge)
        {
            if (nodenametobecopied != "")
            {
                QMenu* menu = new QMenu;
                QAction* pasteaction = menu->addAction("Paste");
                connect(pasteaction, SIGNAL(triggered()), this, SLOT(pastecopieddnode()));
                QAction* selectedAction = menu->exec(mapToGlobal(event->pos()));
                qDebug() << mapToGlobal(event->pos());
            }
        }

    }
    

    //QGraphicsView::mousePressEvent(event);
}
void DiagramView::mouseMoveEvent(QMouseEvent *event)
{
    if (RecreateGraphics)
    {
        mainWindow()->RecreateGraphicItemsFromSystem(false); 
        RecreateGraphics = false; 
        return; 
    }
    //	//qDebug() << "Mouse MOVE, button: " << event->button() << ", modifier: " << event->modifiers() << ", buttons: " << event->buttons();
    _x = mapToScene(event->pos()).x();
    _y = mapToScene(event->pos()).y();
    // Its own permanent slot in the status bar, so it no longer wipes out the link
    // instructions on every mouse move.
    mainWindow()->ShowCursorPosition(_x, _y);
    int xx = _x;// mapToScene(event->pos()).x();
    int yy = _y;// mapToScene(event->pos()).y();

    if (event->buttons() == Qt::MiddleButton && Operation_Mode == Operation_Modes::Pan)
    {
        QMouseEvent *newEvent = new QMouseEvent(event->type(), event->localPos(), Qt::LeftButton, Qt::MouseButtons(1), event->modifiers());
        //		QGraphicsView::mousePressEvent(newEvent);
        QGraphicsView::mouseMoveEvent(newEvent);
        delete newEvent;
        return;
    }

    if (event->buttons() == Qt::LeftButton && Operation_Mode == Operation_Modes::NormalMode && dragMode() == DragMode::RubberBandDrag)
    {
        QGraphicsView::mouseMoveEvent(event);
        //qDebug() << event->x() << rubberBandRect().x();
        if (event->x() > rubberBandRect().x()) //Dragging to the right
        {
            for (Edge* item : edges(items(rubberBandRect())))
                item->setFlag(QGraphicsItem::ItemIsSelectable, false);
        }
        else
        {
            for (Node* item : nodes(items(rubberBandRect())))
                item->setFlag(QGraphicsItem::ItemIsSelectable, false);

        }
        return;
    }

    bool cursorModeNormal = true;
    setToolTip("");
    QGraphicsView::mouseMoveEvent(event);
    QString txt;
    Node *n1 = qgraphicsitem_cast<Node*> (itemAt(event->pos())); //Get the item at the position
    if (n1) //itemType == Object_Types::Block)
    {
        if (!n1->object())
        {
            mainWindow()->RecreateGraphicItemsFromSystem();
            return;
        }


        txt = QString("%1: %2").arg(QString::fromStdString(n1->object()->GetType())).arg(QString::fromStdString(n1->object()->GetName()));
        QString toolTip = QString("Type: %1\nName: %2").arg(QString::fromStdString(n1->object()->GetType())).arg(QString::fromStdString(n1->object()->GetName()));

        //if (n1->errors.count()) toolTip.append(QString("\n%1 Error(s)").arg(n1->errors.count()));
        //if (n1->warnings.count()) toolTip.append(QString("\n%1 Warning(s)").arg(n1->warnings.count()));
        setToolTip(toolTip);
    }
    //for (Node* n in Nodes())
    //	if (n!=n1) n->setBold(false);
    Edge *e1 = qgraphicsitem_cast<Edge*> (itemAt(event->pos())); //Get the item at the position
    if (e1)
    {
        //		e1->setBold(true);
        //		e1->update();
        //txt = QString("%1, %2: %3").arg(c2->ObjectType().GuiObject).arg(c2->ObjectType().ObjectType).arg(c2->Name());
        QString toolTip = QString("%1, %2").arg(QString::fromStdString(e1->object()->GetType())).arg(QString::fromStdString(e1->object()->GetName()));
        //QString toolTip = QString("Type: %1\nName: %2").arg(c1->ObjectType().ObjectType).arg(c1->Name());
        //toolTip.append(QString("\nBottom Elevation: %1").arg(c1->val("z0").toStringUnit()));
        //if (c1->errors.count()) toolTip.append(QString("\n%1 Error(s)").arg(c1->errors.count()));
        //if (c1->warnings.count()) toolTip.append(QString("\n%1 Warning(s)").arg(c1->warnings.count()));
        setToolTip(toolTip);

    }
    //for (Edge*e in Edges())
    //	if (e!=e1) e->setBold(false);
    //update();
    emit Mouse_Pos(_x, _y, txt);
    if (Operation_Mode == Operation_Modes::Node1_selected && Node1 && tempRay)
    {
        // Look through everything under the cursor rather than only the topmost item: a
        // label or a crossing link sitting on top of a block used to make a perfectly
        // good target read as invalid.
        Node *hovered = nullptr;
        Edge *hoverededge = nullptr;
        PickNodeOrEdge(items(event->pos()), hovered, hoverededge);

        const bool validtarget = hovered && hovered->itemType == Object_Types::Block
                                 && hovered->Name() != Node1->Name();
        if (validtarget)
        {
            tempRay->setValidation(true);
            tempRay->adjust(Node1, hovered);
            setCursor(linkCursor);
            mainWindow()->ShowStatusHint(tr("%1:  %2  →  %3   (release to connect)")
                                             .arg(connect_feature, Node1->Name(), hovered->Name()));
        }
        else
        {
            tempRay->setValidation(false);
            QPointF p = QPointF(mapToScene(event->pos()));
            tempRay->adjust(Node1, &p);
            // The pointer says up front that releasing here will not connect anything.
            setCursor(Qt::ForbiddenCursor);
            if (hovered && hovered->Name() == Node1->Name())
                mainWindow()->ShowStatusHint(tr("%1: a link cannot start and end on '%2'.")
                                                 .arg(connect_feature, Node1->Name()));
            else
                mainWindow()->ShowStatusHint(tr("%1 from '%2' - release over the target block.  Esc cancels.")
                                                 .arg(connect_feature, Node1->Name()));
        }
        return;
    }
    if (Operation_Mode == Operation_Modes::NormalMode && dragMode()==DragMode::NoDrag)
    {
        Node *node = qgraphicsitem_cast<Node*> (itemAt(event->pos()));

        if (node)
            if (node->itemType == Object_Types::Block)
            {
                if ((node->corner(xx, yy) == topleft) || (node->corner(xx, yy) == bottomright))
                {
                    setCursor(Qt::SizeFDiagCursor);
                    cursorModeNormal = false;
                }
                if ((node->corner(xx, yy) == topright) || (node->corner(xx, yy) == bottomleft))
                {
                    setCursor(Qt::SizeBDiagCursor);
                    cursorModeNormal = false;
                }

                if (node->corner(xx, yy) == none)
                {	if (node->edge(xx, yy) != noside)
                    {
                        setCursor(Qt::CrossCursor);
                        cursorModeNormal = false;
                    }
                    else
                    {
                        setCursor(Qt::ArrowCursor);
                        cursorModeNormal = false;
                    }
                }
            }
    }
    if ((Operation_Mode == Operation_Modes::resizeNode) && (event->buttons() == Qt::LeftButton))
    {
        int xx = int(mapToScene(event->pos()).x());
        int yy = int(mapToScene(event->pos()).y());
        int px = int(resizenode->x());
        int py = int(resizenode->y());
        int pw = resizenode->Width();
        int ph = resizenode->Height();
        int minH = resizenode->minH, minW = resizenode->minW;
        mainWindow()->SetActiveUndo();
        if (resizecorner == topleft && (px - xx + pw) > minW && (py - yy + ph) > minH)
        {
            resizenode->setX(xx);
            resizenode->setWidth(px - xx + pw);
            resizenode->setY(yy);
            resizenode->setHeight(py - yy + ph);
            mainWindow()->GetSystem()->object(resizenode->Name().toStdString())->SetProperty("x", aquiutils::numbertostring(xx));
            mainWindow()->GetSystem()->object(resizenode->Name().toStdString())->SetProperty("y", aquiutils::numbertostring(yy));
            mainWindow()->GetSystem()->object(resizenode->Name().toStdString())->SetProperty("_width", aquiutils::numbertostring(px - xx + pw));
            mainWindow()->GetSystem()->object(resizenode->Name().toStdString())->SetProperty("_height", aquiutils::numbertostring(py - yy + ph));
            
        }
        if (resizecorner == bottomleft && (px - xx + pw) > minW && (yy - py) > minH)
        {
            resizenode->setX(xx);
            resizenode->setWidth(px - xx + pw);
            //resizenode->setY(yy);
            resizenode->setHeight(yy - py);
            mainWindow()->GetSystem()->object(resizenode->Name().toStdString())->SetProperty("x", aquiutils::numbertostring(xx));
            mainWindow()->GetSystem()->object(resizenode->Name().toStdString())->SetProperty("_width", aquiutils::numbertostring(px - xx + pw));
            mainWindow()->GetSystem()->object(resizenode->Name().toStdString())->SetProperty("_height", aquiutils::numbertostring(py - yy + ph));
        }
        if (resizecorner == topright && (xx - px) > minW && (py - yy + ph) > minH)
        {
            //resizenode->setX(xx);
            resizenode->setWidth(xx - px);
            resizenode->setY(yy);
            resizenode->setHeight(py - yy + ph);
            
            mainWindow()->GetSystem()->object(resizenode->Name().toStdString())->SetProperty("y", aquiutils::numbertostring(yy));
            mainWindow()->GetSystem()->object(resizenode->Name().toStdString())->SetProperty("_width", aquiutils::numbertostring(xx-px));
            mainWindow()->GetSystem()->object(resizenode->Name().toStdString())->SetProperty("_height", aquiutils::numbertostring(py - yy + ph));
            

        }
        if (resizecorner == bottomright && (xx - px) > minW && (yy - py) > minH)
        {
            //resizenode->setX(xx);
            resizenode->setWidth(xx - px);
            //resizenode->setY(yy);
            resizenode->setHeight(yy - py);
            
            mainWindow()->GetSystem()->object(resizenode->Name().toStdString())->SetProperty("_width", aquiutils::numbertostring(xx-px));
            mainWindow()->GetSystem()->object(resizenode->Name().toStdString())->SetProperty("_height", aquiutils::numbertostring(yy-py));
        }
        // Resizing a composite repositions its members relative to the new origin.
        if (Composite *composite = mainWindow()->GetSystem()->composite(resizenode->Name().toStdString()))
            composite->ApplyGeometry(mainWindow()->GetSystem());
        resizenode->update();
        mainWindow()->AddStatetoUndoData();
        for(Edge *edge : resizenode->edges())
            edge->adjust();
    }
    if (cursorModeNormal)
        setCursor(Qt::ArrowCursor);
}
void DiagramView::mouseReleaseEvent(QMouseEvent *event)
{
    mainWindow()->SetActiveUndo();
    if (RecreateGraphics)
    {
        mainWindow()->RecreateGraphicItemsFromSystem(false);
        RecreateGraphics = false;
        return;
    }
    if (event->button() == Qt::LeftButton && Operation_Mode == Operation_Modes::NormalMode && dragMode() == DragMode::RubberBandDrag)
    {
        for (Node* item : Nodes())
            item->setFlag(QGraphicsItem::ItemIsSelectable, true);
        for (Edge* item : Edges())
            item->setFlag(QGraphicsItem::ItemIsSelectable, true);
		UpdateSceneRect(); 
    }
    if (event->button() == Qt::MiddleButton && Operation_Mode == Operation_Modes::Pan)
    {
        setMode(Operation_Modes::NormalMode);
        QMouseEvent *newEvent = new QMouseEvent(event->type(), event->localPos(), Qt::LeftButton, Qt::MouseButtons(1), event->modifiers());
        QGraphicsView::mouseReleaseEvent(newEvent);
        delete newEvent;
        return;

    }
    if (event->button() == Qt::LeftButton && Operation_Mode == Operation_Modes::ZoomWindow)
    {
        QRectF rect = MainGraphicsScene->sceneRect();
        int x_new = mapToScene(event->pos()).x();
        int y_new = mapToScene(event->pos()).y();
        //qDebug()<<event->pos().x()<<","<<event->pos().y()<<","<<x_new<<","<<y_new;
        setMode(Operation_Modes::NormalMode);
        QRectF newRect = QRectF(min(x_ini,x_new),min(y_ini,y_new),abs(x_new-x_ini),abs(y_new-y_ini));

        float f = min(float(rect.width())/float(newRect.width()),float(rect.height())/float(newRect.height()));
        //qDebug()<<f;
//        MainGraphicsScene->setSceneRect(newRect);
//        scale(f,f);

        rect = MainGraphicsScene->sceneRect();
        fitInView(newRect,Qt::KeepAspectRatio);
        mainWindow()->SetZoomWindow(false);
        setModeCursor();
        return;

    }
    QGraphicsView::mouseReleaseEvent(event); //Call the ancestor

    switch (Operation_Mode) {
    case Operation_Modes::Pan:
    {
        Operation_Mode = Operation_Modes::NormalMode;
        mainWindow()->SetPan(false);
        setModeCursor();
        break;
    }
    case Operation_Modes::ZoomWindow:
    {
        Operation_Mode = Operation_Modes::NormalMode;

        mainWindow()->SetZoomWindow(false);
        setModeCursor();
        break;
    }
    case Operation_Modes::Draw_Connector:
    {
        break;
    }
    case Operation_Modes::resizeNode:
    {
        setMode(NormalMode, true);
        break;
    }
    case Operation_Modes::NormalMode:
    {
        if (dragMode() != DragMode::RubberBandDrag)
        {

        }
        QList<QGraphicsItem*> nodeedges = items(event->pos());
        QList<Edge*> edgelist;
        QList<Node*> nodelist;

        Edge *edge=nullptr;
        Node *node=nullptr;
        if (nodeedges.size()>0)
        {
            for (unsigned int i=0; i<nodeedges.size(); i++) {nodeedges[i]->setSelected(false);nodeedges[i]->setZValue(-2);}
            PickNodeOrEdge(nodeedges, node, edge);
            if (node)
            {
                node->setSelected(true);
                node->setZValue(100);
                mainWindow()->ShowSelectedNode(node);
            }
            else if (edge)
            {
                edge->setSelected(true);
                edge->setZValue(100);
                // What the user asked for: the selected link's type and its two endpoints.
                mainWindow()->ShowSelectedEdge(edge);
            }
        }
        else
        {
            UnSelectAll();
            mainWindow()->ShowStatusHint("");
        }

        if (event->button() == Qt::LeftButton && dragMode()!=DragMode::RubberBandDrag)
        {   if (event->modifiers()) {
                if (node)
                if (node->itemType==Object_Types::Block)
                {
                    if (selectedNodes().contains(node))
                        node->setSelected(true);
                    else
                        node->setSelected(false);
                }
                if (edge)
                if (edge->itemType==Object_Types::Connector)
                {
                    if (selectedEdges().contains(edge))
                        edge->setSelected(false);
                    else
                        edge->setSelected(true);
                }
            }
            else {
                if (node)
                {   for (Node * node : Nodes())
                            node->setFlag(QGraphicsItem::ItemIsMovable, false);
                }
                if (edge)
                {
                    if (edge->dist(mapToScene(event->pos())) < 120)
                        edge->setSelected(true);
                }
                //if (!node && !edge) deselectAll();
            }
        }
        break;
    }
    case Operation_Modes::Node1_selected:
    {
        if (Node1 == nullptr || connect_feature=="")
        {
            CancelLinkDrawing();
            break;
        }

        Node *source = Node1;
        const QString linktype = connect_feature;

        // itemAt() returns the topmost item of any kind - the old static_cast<Node*> of
        // an Edge or a label was undefined behaviour, and reading itemType off it is
        // what made drops land in unpredictable places.
        Node *child = nullptr;
        Edge *hoverededge = nullptr;
        PickNodeOrEdge(items(event->pos()), child, hoverededge);

        if (!child || child->itemType != Object_Types::Block)
        {
            // Every abandoned attempt now leaves the tool armed and says why, instead of
            // silently dropping into a state where the button looked active but was not.
            CancelLinkDrawing(tr("%1 cancelled - the link has to end on a block.").arg(linktype));
            break;
        }
        if (child == source)
        {
            CancelLinkDrawing(tr("%1 cancelled - a link cannot start and end on '%2'.")
                                  .arg(linktype, source->Name()));
            break;
        }

        // Tear the rubber band down before creating the link so the scene is clean
        // whichever way the creation goes.
        if (tempRay)
        {
            MainGraphicsScene->removeItem(tempRay);
            delete tempRay;
            tempRay = nullptr;
        }
        source->setFlag(QGraphicsItem::ItemIsMovable, true);
        Node1 = nullptr;

#ifdef GIFMOD_APP
        QString edgetype = linktype;
        if (linktype == gifmodui::ConnectorTool())
        {
            QString why;
            edgetype = gifmodui::ResolveConnectorType(mainWindow()->GetSystem(), source->Name().toStdString(),
                                                      child->Name().toStdString(), false, &why);
            if (edgetype.isEmpty())
            {
                CancelLinkDrawing(tr("Connector not added - %1.").arg(why));
                break;
            }
        }
        Edge *newedge = new Edge(source, child, edgetype, this);
#else
        Edge *newedge = new Edge(source, child, linktype, this);
#endif
        if (!newedge->IsValid())
        {
            const QString why = newedge->LastError().isEmpty()
                                    ? tr("the link could not be created")
                                    : newedge->LastError();
            delete newedge;
            CancelLinkDrawing(tr("%1 not added - %2.").arg(linktype, why));
            break;
        }

        emit changed();
        // One link per activation of the tool. ClearLinkMode() unchecks the toolbar
        // button and returns the view to NormalMode, which is what makes blocks and
        // links selectable again - Draw_Connector holds ItemIsSelectable off, so
        // staying armed left nothing clickable right after a link was drawn.
        mainWindow()->ClearLinkMode();
        // After ClearLinkMode(), which clears the status bar.
        mainWindow()->ShowStatusHint(tr("%1 added:  %2  →  %3")
                                         .arg(linktype, source->Name(), child->Name()));
        break;
    }
    //	default:
    }
    bool _changed = false;
    for (Node *n : Nodes())
    {
        if (specs[n->Name()]["x"].toFloat() != n->x() ||
            specs[n->Name()]["y"].toFloat() != n->y() ||
            specs[n->Name()]["w"].toInt() != n->Width() ||
            specs[n->Name()]["h"].toInt() != n->Height())
        {
            _changed = true;
            specs[n->Name()]["x"] = QString::number(n->x());
            specs[n->Name()]["y"] = QString::number(n->y());
            specs[n->Name()]["w"] = QString::number(n->Width());
            specs[n->Name()]["h"] = QString::number(n->Height());
            if (n->object())
            {
                n->object()->SetVal("x",n->x());
                n->object()->SetVal("y",n->y());
                n->object()->SetVal("_width", n->Width());
                n->object()->SetVal("_height", n->Height());
                // Moving a composite has to carry its members with it, so that
                // ungrouping later leaves them where the user expects.
                if (Composite *composite = mainWindow()->GetSystem()->composite(n->Name().toStdString()))
                    composite->ApplyGeometry(mainWindow()->GetSystem());
            }
        }
    }
    if (_changed)
    {
        emit changed();
        mainWindow()->AddStatetoUndoData();
    }
        //gwChanged();


}
bool DiagramView::deleteselectednode(QString nodename)
{
    mainWindow()->SetActiveUndo();
    if (QMessageBox::question(this, tr("Delete"),
        "Are you sure you want to delete '" + nodename + "'", QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
    {
        if (nodename=="")
            mainWindow()->GetSystem()->Delete(nodenametobedeleted.toStdString());
        else
            mainWindow()->GetSystem()->Delete(nodename.toStdString());
        UnSelectAll();

        mainWindow()->PopulatePropertyTable(nullptr);
        mainWindow()->GetSystem()->SetVariableParents();
        mainWindow()->RefreshTreeView();
        RecreateGraphics = true; 
        return true;
        mainWindow()->AddStatetoUndoData();
    }
    return false;
}

void DiagramView::wheelEvent(QWheelEvent* pWheelEvent)
{
    if (RecreateGraphics)
    {
        mainWindow()->RecreateGraphicItemsFromSystem(false);
        RecreateGraphics = false;
        return;
    }
    //if (pWheelEvent->modifiers() & Qt::ControlModifier)
    {
        // Do a wheel-based zoom about the cursor position
        double angle = pWheelEvent->angleDelta().y();
        double factor = qPow(1.0015, angle);

        auto targetViewportPos = pWheelEvent->position();
        auto targetScenePos = mapToScene(pWheelEvent->position().toPoint());

        scale(factor, factor);
        centerOn(targetScenePos);
        QPointF deltaViewportPos = targetViewportPos - QPointF(viewport()->width() / 2.0, viewport()->height() / 2.0);
        QPointF viewportCenter = mapFromScene(targetScenePos) - deltaViewportPos;
        centerOn(mapToScene(viewportCenter.toPoint()));

        return;
    }
}
void DiagramView::copyselectednode(QString nodename)
{
    QString sourcename = (nodename == "") ? nodenametobedeleted : nodename;

    // Copying a composite copies the whole component: the group-level property
    // values are carried over and the members and internal links are recreated
    // from the type on paste. External links are not copied.
    if (Composite *source = mainWindow()->GetSystem()->composite(sourcename.toStdString()))
    {
        copied_composite = Composite(*source);
        copied_composite.SetVal("x", source->GetProperty("x") + 210);
        copied_composite.SetVal("y", source->GetProperty("y") + 210);
        copied_composite.MemberNames().clear();
        copied_composite.InternalLinkNames().clear();
        copied_composite.AssignRandomPrimaryKey();
        copied_composite.SetName(mainWindow()->CreateNewName(copied_composite.GetType()));
        copied_is_composite = true;
        return;
    }
    copied_is_composite = false;

    if (nodename == "")
    {
        copied_block = Block(*(mainWindow()->GetSystem()->block(nodenametobedeleted.toStdString())));
        copied_block.SetVal("x", mainWindow()->GetSystem()->block(nodenametobedeleted.toStdString())->GetProperty("x") + 210);
        copied_block.SetVal("y", mainWindow()->GetSystem()->block(nodenametobedeleted.toStdString())->GetProperty("y") + 210);
        copied_block.deletelinkstofrom();
    }
    else
    {
        copied_block = Block(*(mainWindow()->GetSystem()->block(nodename.toStdString())));
        copied_block.SetVal("x", mainWindow()->GetSystem()->block(nodename.toStdString())->GetProperty("x") + 210);
        copied_block.SetVal("y", mainWindow()->GetSystem()->block(nodename.toStdString())->GetProperty("y") + 210);
        copied_block.deletelinkstofrom();
    }
    copied_block.AssignRandomPrimaryKey();
    copied_block.SetName(mainWindow()->CreateNewName(copied_block.GetType()));
}

void DiagramView::pastecopieddnode()
{
    mainWindow()->SetActiveUndo();

    if (copied_is_composite)
    {
        mainWindow()->GetSystem()->AddComposite(copied_composite, false);
        Composite *pasted = mainWindow()->GetSystem()->composite(copied_composite.GetName());
        if (pasted)
            pasted->Instantiate(mainWindow()->GetSystem());
        mainWindow()->GetSystem()->SetVariableParents();
        mainWindow()->resetPropModel();
        mainWindow()->PopulatePropertyTable(nullptr);
        mainWindow()->RecreateGraphicItemsFromSystem(false);
        mainWindow()->RefreshTreeView();
        nodenametobecopied = "";
        mainWindow()->AddStatetoUndoData();
        return;
    }

    mainWindow()->GetSystem()->AddBlock(copied_block, false);
    Node* node = new Node(this, mainWindow()->GetSystem());
    repaint();
    node->SetObject(mainWindow()->GetSystem()->object(copied_block.GetName()));
    mainWindow()->resetPropModel(); 
    mainWindow()->PopulatePropertyTable(nullptr); 
    mainWindow()->RefreshTreeView();
    nodenametobecopied = "";
    mainWindow()->AddStatetoUndoData();
    
}

void DiagramView::showgraph()
{
    QAction* act = qobject_cast<QAction*>(sender());
    QString item = act->data().toString().split(";")[1];

    if (aquiutils::lookup(mainwindow->GetSystem()->GetOutputs().getSeriesNames(),item.toStdString())!=-1)
    {
        // Parse the output name: ObjectName_PropertyName
        Quan* quan = nullptr;

        QStringList parts = item.split('_');

        // Try each possible split point (at least 1 part for object, 1 for property)
        for (int i = 1; i < parts.size(); i++)
        {
            QString objectName = parts.mid(0, i).join('_');
            QString quanName = parts.mid(i).join('_');

            qDebug() << "Trying split:";
            qDebug() << "  Object:" << objectName;
            qDebug() << "  Quantity:" << quanName;

            // Check if this object exists AND has this quantity
            if (mainwindow->GetSystem()->object(objectName.toStdString()))
            {
                if (mainwindow->GetSystem()->object(objectName.toStdString())->HasQuantity(quanName.toStdString()))
                {
                    quan = mainwindow->GetSystem()->object(objectName.toStdString())->Variable(quanName.toStdString());
                    qDebug() << "  ✓ Found valid object and property!";
                    break;  // Stop at first valid match
                }
            }
        }

        if (!quan)
        {
            qDebug() << "  No valid object/property combination found";
        }

#ifndef QCharts
        Plotter *plot = mainwindow->Plot(mainwindow->GetSystem()->GetOutputs()[item.toStdString()]);
#else
        QPlotWindow *plot;
        if (quan)
        {
            qDebug() << "Plotting with unit conversion support";
            plot = mainwindow->Plot(mainwindow->GetSystem()->GetOutputs()[item.toStdString()], quan);
        }
        else
        {
            qDebug() << "Plotting without unit conversion (no Quan found)";
            plot = mainwindow->Plot(mainwindow->GetSystem()->GetOutputs()[item.toStdString()]);
        }
#endif
        plot->SetYAxisTitle(act->text());
    }
    else
    {
        QMessageBox::critical(mainwindow,"There is no results!", "There is no results!", QMessageBox::Ok);
    }
}

void DiagramView::updateNodeCoordinates()
{
    for (Node *n : Nodes())
    {
        if (specs[n->Name()]["x"].toFloat() != n->x() ||
            specs[n->Name()]["y"].toFloat() != n->y() ||
            specs[n->Name()]["w"].toFloat() != n->Width() ||
            specs[n->Name()]["h"].toFloat() != n->Height())
        {
            specs[n->Name()]["x"] = QString::number(n->x());
            specs[n->Name()]["y"] = QString::number(n->y());
            specs[n->Name()]["w"] = QString::number(n->Width());
            specs[n->Name()]["h"] = QString::number(n->Height());
        }
    }
}

QList<Node*> DiagramView::nodes(const QList<QGraphicsItem*> items) const
{
    QList<Node *> nodes;
    for(QGraphicsItem *item : items)
    {
        if (Node *node = qgraphicsitem_cast<Node *>(item))
            nodes << node;
    }
    return nodes;
}
QList<Edge*> DiagramView::edges(const QList<QGraphicsItem*>items) const
{
    QList<Edge *> edges;
    for(QGraphicsItem *item : items)
    {
        if (Edge *edge = qgraphicsitem_cast<Edge *>(item))
            edges << edge;
    }
    return edges;
}

QList<Node*> DiagramView::selectedNodes() const
{
    QList<Node *> nodes;
    for(QGraphicsItem *item : scene()->items())
    {
        if (Node *node = qgraphicsitem_cast<Node *>(item))
            if (node->isSelected())
                nodes << node;
    }
    return nodes;
}

QList<Edge*> DiagramView::selectedEdges() const
{
    QList<Edge *> edges;
    for(QGraphicsItem *item : scene()->items())
    {
        if (Edge *edge = qgraphicsitem_cast<Edge *>(item))
            if (edge->isSelected())
                edges << edge;
    }
    return edges;
}

QList<Node*> DiagramView::Nodes() const
{
    QList<Node *> nodes;
    foreach(QGraphicsItem *item, scene()->items()) {
        if (Node *node = qgraphicsitem_cast<Node *>(item))
        {
            nodes << node;
        }
    }
    return(nodes);
}

QList<Edge *> DiagramView::Edges() const
{
    QList<Edge *> edges;
    for(QGraphicsItem *item : scene()->items())
    {
        if (Edge *edge = qgraphicsitem_cast<Edge *>(item))
            edges << edge;
    }
    return(edges);
}

Operation_Modes DiagramView::setMode(int i)
{
    return(setMode(Operation_Modes::NormalMode, true));
}

Operation_Modes DiagramView::setMode(Operation_Modes OMode, bool back)
{
    static QList<Operation_Modes> Modes;
    bool select, move;
    if (!back)
    {
        Operation_Mode = OMode;
        Modes.push_back(OMode);
    }
    else
    {
        if (Modes.size() < 2)
        {
            Operation_Mode = Operation_Modes::NormalMode;
            setModeCursor();
            return(Operation_Mode);
        }
        Modes.pop_back();
        Operation_Mode = Modes[Modes.size()-1];
    }
    switch (Operation_Mode) {
    case Operation_Modes::Draw_Connector:
        setModeCursor();
        setDragMode(QGraphicsView::NoDrag);
        move = false;
        select = false;
        break;
    case Operation_Modes::Pan:
        setModeCursor();
        setDragMode(QGraphicsView::ScrollHandDrag);
        move = true;
        select = false;
        break;
/*	case Operation_Modes::Pan_Started:
        setCursor(Qt::ClosedHandCursor);
        break;*/
    case Operation_Modes::Node1_selected:
        setModeCursor();
        setDragMode(QGraphicsView::NoDrag);
        move = false;
        select = false;
        break;
    case Operation_Modes::resizeNode:
        //setCursor(Qt::CrossCursor);
        move = false;
        select = false;
        break;
    case Operation_Modes::NormalMode:
        setModeCursor();
        setDragMode(QGraphicsView::RubberBandDrag);
        select = true;
        move = false;
        break;
    }
    foreach(Node *node, Nodes())
    {
        node->setFlag(QGraphicsItem::ItemIsMovable, move);
        node->setFlag(QGraphicsItem::ItemIsSelectable, select);
    }
    foreach(Edge *edge, Edges())
        edge->setFlag(QGraphicsItem::ItemIsSelectable, select);
    return (Operation_Mode);
}

void DiagramView::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape)
    {
        if (Operation_Mode == Operation_Modes::Node1_selected)
        {
            CancelLinkDrawing();
            mainWindow()->ClearLinkMode();
            return;
        }
        if (Operation_Mode == Operation_Modes::Draw_Connector)
        {
            mainWindow()->ClearLinkMode();
            return;
        }
    }
    QGraphicsView::keyPressEvent(event);
}

Operation_Modes DiagramView::setModeCursor()
{
    switch (Operation_Mode) {
    case Operation_Modes::Draw_Connector:
        // Carries the icon of the armed link type - see setconnectfeature().
        setCursor(linkCursor);
        break;
    case Operation_Modes::Pan:
        setCursor(Qt::OpenHandCursor);
        break;
    case Operation_Modes::ZoomWindow:
        setCursor(Qt::CrossCursor);
        break;
    case Operation_Modes::Node1_selected:
        setCursor(linkCursor);
        break;
    case Operation_Modes::resizeNode:
        break;
    case Operation_Modes::NormalMode:
        setCursor(Qt::ArrowCursor);
        break;
    }
    return (Operation_Mode);
}


void DiagramView::nodeContextMenuRequested(Node* n, QPointF pos, QMenu *menu)
{
    bool called_by_clicking_on_graphical_object = false;
    if (!menu) {
        menu = new QMenu;
        // label
        QLabel *text = new QLabel(n->Name(), this);
        text->setStyleSheet("color: blue");
        // init widget action
        QWidgetAction *widAct= new QWidgetAction(this);
        widAct->setDefaultWidget(text);
        menu->addAction(widAct);
        menu->addSeparator();
        QAction *deleteaction = menu->addAction("Delete");
        called_by_clicking_on_graphical_object = true;
        nodenametobedeleted = n->Name(); 
        connect(deleteaction, SIGNAL(triggered()), this, SLOT(deleteselectednode()));
    }
    
    QAction* copyaction = menu->addAction("Copy");
    nodenametobecopied = n->Name();
    connect(copyaction, SIGNAL(triggered()), this, SLOT(copyselectednode()));

    // A composite can be exploded into the plain blocks and links it is made
    // of. One-way: there is no regroup.
    if (mainWindow()->GetSystem()->composite(n->Name().toStdString()))
    {
        QAction* ungroupaction = menu->addAction("Ungroup");
        ungroupaction->setObjectName(n->Name());
        called_by_clicking_on_graphical_object = true;
        connect(ungroupaction, SIGNAL(triggered()), mainWindow(), SLOT(onungroupcomposite()));
    }

    menu->addAction("Select");
    menu->addSeparator();
    QMenu* results = menu->addMenu("Results");
    if (Composite *composite = mainWindow()->GetSystem()->composite(n->Name().toStdString()))
    {
        // A composite is not simulated itself - the results belong to its
        // members, so group them one submenu per member and internal link.
        vector<string> owned = composite->MemberNames();
        const vector<string> &internals = composite->InternalLinkNames();
        owned.insert(owned.end(), internals.begin(), internals.end());

        for (unsigned int m = 0; m < owned.size(); m++)
        {
            Object *member = mainWindow()->GetSystem()->object(owned[m]);
            if (!member) continue;

            // Label with the member's role, not its instance-qualified name.
            QString label = QString::fromStdString(owned[m]);
            QString prefix = n->Name() + QString(COMPOSITE_MEMBER_SEPARATOR);
            if (label.startsWith(prefix))
                label = label.mid(prefix.length());

            QMenu *membermenu = results->addMenu(label);
            vector<string> items = member->ItemswithOutput();
            for (unsigned int i = 0; i < items.size(); i++)
            {
                QAction* graphaction = membermenu->addAction(QString::fromStdString(member->Variable(items[i])->Description(true)));
                QVariant v = QVariant::fromValue(QString::fromStdString(items[i]) + ";" + QString::fromStdString(member->Variable(items[i])->GetOutputItem()));
                graphaction->setData(v);
                called_by_clicking_on_graphical_object = true;
                connect(graphaction, SIGNAL(triggered()), this, SLOT(showgraph()));
            }
            if (items.size() == 0)
                membermenu->setEnabled(false);
        }
    }
    else
    for (unsigned int i = 0; i < n->object()->ItemswithOutput().size(); i++)
    {
        timeseriestobeshown = QString::fromStdString(n->object()->ItemswithOutput()[i]);
        QAction* graphaction = results->addAction(QString::fromStdString(n->object()->Variable(timeseriestobeshown.toStdString())->Description(true)));
        QVariant v = QVariant::fromValue(timeseriestobeshown + ";" + QString::fromStdString(n->object()->Variable(timeseriestobeshown.toStdString())->GetOutputItem()));
        graphaction->setData(v);
        called_by_clicking_on_graphical_object = true;
        connect(graphaction, SIGNAL(triggered()), this, SLOT(showgraph()));
    }

    QMap < QAction *, QStringList> menuKey;

    QAction *selectedAction;
    if (called_by_clicking_on_graphical_object)
        selectedAction = menu->exec(mapToGlobal(mapFromScene(pos.toPoint())));
    else
        selectedAction = menu->exec(pos.toPoint());

    if (selectedAction != nullptr)
    {
        if (selectedAction->text() == "Select")
            n->setSelected(true);
        //qDebug()<<selectedAction->text();
        if (selectedAction->text().left(6) == "Delete")
        {
        //qDebug()<<"Here we have to delete the object";
        // Need work
        };


        if (menuKey.keys().contains(selectedAction))
        {

        }
    }

}

void DiagramView::UnSelectAll()
{
    mainwindow->PopulatePropertyTable(nullptr);
    for (int i = 0; i<Edges().count(); i++)
        Edges()[i]->setSelected(false);

    for (int i = 0; i<Nodes().count(); i++)
        Nodes()[i]->setSelected(false);


}

void DiagramView::edgeContextMenuRequested(Edge* e, QPointF pos, QMenu *menu)
{
    QAction *deleteAction;
    bool called_by_clicking_on_graphical_object = false;
    if (!menu) {
        menu = new QMenu();
        QLabel *text = new QLabel(e->Name(), this);
        text->setStyleSheet("color: blue");
        // init widget action
        QWidgetAction *widAct= new QWidgetAction(this);
        widAct->setDefaultWidget(text);
        menu->addAction(widAct);
        menu->addSeparator();
        deleteAction = menu->addAction("Delete");
        called_by_clicking_on_graphical_object = true;
        nodenametobedeleted = e->Name();
        connect(deleteAction, SIGNAL(triggered()), this, SLOT(deleteselectednode()));

    }
    QAction *markAction = menu->addAction("Select");

    menu->addSeparator();
    QMenu* results = menu->addMenu("Results");
    for (unsigned int i = 0; i < e->object()->ItemswithOutput().size(); i++)
    {
        timeseriestobeshown = QString::fromStdString(e->object()->ItemswithOutput()[i]);
        QAction* graphaction = results->addAction(QString::fromStdString(e->object()->Variable(timeseriestobeshown.toStdString())->Description(true)));
        QVariant v = QVariant::fromValue(timeseriestobeshown + ";" + QString::fromStdString(e->object()->Variable(timeseriestobeshown.toStdString())->GetOutputItem()));
        graphaction->setData(v);
        called_by_clicking_on_graphical_object = true;
        connect(graphaction, SIGNAL(triggered()), this, SLOT(showgraph()));
    }


    QAction *selectedAction;
    if (called_by_clicking_on_graphical_object)
        selectedAction = menu->exec(mapToGlobal(mapFromScene(pos.toPoint())));
    else
        selectedAction = menu->exec(pos.toPoint());


}

Node* DiagramView::node(const QString &name) const
{
    for (Node* i : Nodes())
        if (i->Name() == name)
            return i;
    return nullptr;
}

Edge* DiagramView::edge(const QString &name) const
{
    for (Edge* i : Edges())
        if (i->Name() == name) return i;
    return nullptr;
}

void DiagramView::scaleView(qreal scaleFactor)
{
    qreal factor = transform().scale(scaleFactor, scaleFactor).mapRect(QRectF(0, 0, 1, 1)).width();
    if ((factor < 0.03 && scaleFactor<1) || (factor > 100 && scaleFactor>1))
        return;

    scale(scaleFactor, scaleFactor);
}

void DiagramView::sceneChanged()
{
    QRectF rect = MainGraphicsScene->sceneRect();
    QRectF newRect = MainGraphicsScene->itemsBoundingRect();
    float width = float(newRect.width());
    float height = float(newRect.height());
    float scale = float(1.1);
    newRect.setLeft(newRect.left() - int((scale-1)/2*width));
    newRect.setTop(newRect.top() - int((scale-1)/2*height));
    newRect.setWidth(int(width * scale));
    newRect.setHeight(int(height * scale));

    newRect.setLeft(min(rect.left(), newRect.left()));
    newRect.setTop(min(rect.top(), newRect.top()));
    newRect.setWidth(max(rect.width(), newRect.width()));
    newRect.setHeight(max(rect.height(), newRect.height()));

    MainGraphicsScene->setSceneRect(newRect);
}

void DiagramView::DeleteAllItems()
{
    scene()->clear();
}

void DiagramView::UpdateSceneRect()
{
    // Get the bounding rectangle of all items
    QRectF itemsRect = MainGraphicsScene->itemsBoundingRect();

    // Add some margin around the items (e.g., 500 pixels on each side)
    qreal margin = 500.0;
    itemsRect.adjust(-margin, -margin, margin, margin);

    // Update the scene rect to include all items plus margin
    MainGraphicsScene->setSceneRect(itemsRect);
}
