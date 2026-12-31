// api接口 Qt 原生版 — 微信风格界面
#include <QApplication>
#include <QWidget>
#include <QListWidget>
#include <QLabel>
#include <QLineEdit>
#include <QTextEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QSplitter>
#include <QScrollArea>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QFile>
#include <QDir>
#include <QStandardPaths>
#include <QFileDialog>
#include <QInputDialog>
#include <QMessageBox>
#include <QMouseEvent>
#include <QEvent>
#include <QPixmap>
#include <QPainter>
#include <QPainterPath>
#include <QIcon>
#include <QDateTime>
#include <QTimer>
#include <QScrollBar>
#include <QKeyEvent>
#include <QMimeData>
#include <QClipboard>
#include <QBuffer>
#include <functional>
#include <algorithm>

struct Msg{QString role,text,img; qint64 ts=0;};
struct Conn{QString name,base,key,model; QVector<Msg> msgs;};
static QVector<Conn> conns;
static int cur=0;
static QString ownNick="星之卡比", ownAvatar;
static QMap<QString,QString> nickMap, avatarMap;

// ---------- 地址 / Key 纠错 ----------
static QString normalizeBase(QString b){
  b=b.trimmed();
  b.remove(' '); b.remove('\n'); b.remove('\r'); b.remove('\t');
  if(b.isEmpty()) return b;
  if(!b.contains("://")) b="https://"+b;
  // 去掉用户误填的完整接口路径
  for(QString suf:{"/chat/completions","/completions","/models","/responses","/messages"})
    if(b.endsWith(suf)) b.chop(suf.size());
  while(b.endsWith('/')) b.chop(1);
  // 只填了域名时补 /v1
  QUrl u(b);
  if(u.path().isEmpty()||u.path()=="/") b+="/v1";
  return b;
}
static QString cleanKey(QString k){
  k=k.trimmed();
  if(k.startsWith("Bearer ",Qt::CaseInsensitive)) k=k.mid(7);
  k.remove(' '); k.remove('\n'); k.remove('\r'); k.remove('\t');
  k.remove('"'); k.remove('\'');
  return k;
}
static QString cleanModel(QString m){
  m=m.trimmed();
  if(m=="undefined"||m=="null"||m.contains("/chat/completions")) return "";
  return m;
}
static QString friendlyError(int status,const QByteArray& data,const QString& netErr){
  QString raw=QString::fromUtf8(data);
  auto root=QJsonDocument::fromJson(data).object();
  QString msg=root["error"].toObject()["message"].toString();
  if(msg.isEmpty()) msg=root["message"].toString();
  QString low=(msg+" "+raw).toLower();
  if(low.contains("missing_api_key")||low.contains("no api key")||low.contains("api key is required"))
    return "没填 API Key。点左下角齿轮，在设置里把 Key 填上再保存。";
  if(status==401||status==403||low.contains("invalid api key")||low.contains("invalid_api_key")||low.contains("unauthorized")||low.contains("incorrect api key"))
    return "Key 不对或没权限（"+QString::number(status)+"）。检查设置里的 API Key 是不是这个接口的、复制全了没有。";
  if(status==404||low.contains("model_not_found")||low.contains("does not exist")||low.contains("unknown model"))
    return "找不到这个模型或地址。点右上角「自动检测模型」选一个列表里的模型；接口地址只填到 /v1。";
  if(status==429||low.contains("rate_limit")||low.contains("overloaded")||low.contains("at capacity")||low.contains("too many requests"))
    return "对方服务器忙/限流了（不是您填错）。等一会儿再发，或点右上角换个模型试试。";
  if(status>=500) return "对方服务器出错（"+QString::number(status)+"），等一会儿再试。"+(msg.isEmpty()?"":"\n"+msg);
  if(!netErr.isEmpty()&&data.isEmpty())
    return "连不上接口："+netErr+"\n检查接口地址和网络，地址只填到 /v1。";
  if(!msg.isEmpty()) return "接口返回错误："+msg;
  return "接口返回："+raw.left(400);
}

// ---------- 数据存取（exe旁 + AppData 双存，升级不丢 Key） ----------
static QString exeDataPath(){ return QCoreApplication::applicationDirPath()+"/api接口数据.json"; }
static QString appDataPath(){
  QString d=QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
  QDir().mkpath(d); return d+"/api接口数据.json";
}
static QJsonObject toJson(bool withKey){
  QJsonArray arr;
  for(auto &c:conns){QJsonObject o;o["name"]=c.name;o["baseUrl"]=c.base;o["model"]=c.model;
    if(withKey&&!c.key.isEmpty())o["apiKey"]=c.key;
    QJsonArray ms; for(auto &m:c.msgs){QJsonObject mo;mo["role"]=m.role;mo["text"]=m.text;mo["img"]=m.img;mo["ts"]=m.ts;ms.append(mo);}
    o["messages"]=ms; arr.append(o);}
  QJsonObject root; root["app"]="api接口"; root["version"]=2; root["connections"]=arr;
  root["ownNick"]=ownNick; root["ownAvatar"]=ownAvatar;
  QJsonObject nm,am; for(auto it=nickMap.begin();it!=nickMap.end();++it)nm[it.key()]=it.value();
  for(auto it=avatarMap.begin();it!=avatarMap.end();++it)am[it.key()]=it.value();
  root["nicks"]=nm; root["avatars"]=am; return root;
}
static void saveData(bool withKey=true, QString path=""){
  QByteArray bytes=QJsonDocument(toJson(withKey)).toJson();
  if(!path.isEmpty()){ QFile f(path); if(f.open(QIODevice::WriteOnly))f.write(bytes); return; }
  for(QString p:{exeDataPath(),appDataPath()}){ QFile f(p); if(f.open(QIODevice::WriteOnly))f.write(bytes); }
}
static void mergeLoad(QString path){
  QFile f(path); if(!f.open(QIODevice::ReadOnly)) return;
  auto root=QJsonDocument::fromJson(f.readAll()).object();
  if(root.isEmpty()) return;
  QString n=root["ownNick"].toString(); if(!n.isEmpty())ownNick=n;
  QString a=root["ownAvatar"].toString(); if(!a.isEmpty())ownAvatar=a;
  auto nm=root["nicks"].toObject(); for(auto it=nm.begin();it!=nm.end();++it)nickMap[it.key()]=it.value().toString();
  auto am=root["avatars"].toObject(); for(auto it=am.begin();it!=am.end();++it)avatarMap[it.key()]=it.value().toString();
  for(auto v:root["connections"].toArray()){auto o=v.toObject(); Conn c;
    c.name=o["name"].toString(); c.base=normalizeBase(o["baseUrl"].toString());
    c.model=cleanModel(o["model"].toString()); c.key=cleanKey(o["apiKey"].toString());
    for(auto mv:o["messages"].toArray()){auto mo=mv.toObject();
      c.msgs.push_back({mo["role"].toString(),mo["text"].toString(),mo["img"].toString(),(qint64)mo["ts"].toDouble()});}
    if(c.base.isEmpty()) continue;
    bool found=false;
    for(auto &e:conns) if(e.base==c.base){ found=true;
      if(e.key.isEmpty()&&!c.key.isEmpty())e.key=c.key;
      if(c.msgs.size()>e.msgs.size())e.msgs=c.msgs;
      if(!c.model.isEmpty())e.model=c.model;
      if(!c.name.isEmpty())e.name=c.name;
      break; }
    if(!found) conns.push_back(c);}
}
static QString profKey(){ if(conns.isEmpty())return ""; auto &c=conns[cur]; return c.base+"|"+c.model; }
static QString displayName(int i){
  if(i<0||i>=conns.size())return "";
  QString n=nickMap.value(conns[i].base+"|"+conns[i].model);
  if(!n.isEmpty())return n;
  return conns[i].model.isEmpty()?(conns[i].name.isEmpty()?"还没选模型":conns[i].name):conns[i].model;
}

// ---------- 头像 / 图标绘制 ----------
static QPixmap roundedPix(QPixmap src,int size){
  if(src.isNull()) return src;
  src=src.scaled(size,size,Qt::KeepAspectRatioByExpanding,Qt::SmoothTransformation);
  int x=(src.width()-size)/2,y=(src.height()-size)/2;
  src=src.copy(x,y,size,size);
  QPixmap out(size,size); out.fill(Qt::transparent);
  QPainter p(&out); p.setRenderHint(QPainter::Antialiasing);
  QPainterPath path; path.addRoundedRect(0,0,size,size,6,6); p.setClipPath(path);
  p.drawPixmap(0,0,src); return out;
}
static QPixmap blankAvatar(int size){
  QPixmap out(size,size); out.fill(Qt::transparent);
  QPainter p(&out); p.setRenderHint(QPainter::Antialiasing);
  QPainterPath path; path.addRoundedRect(0,0,size,size,6,6); p.setClipPath(path);
  p.fillRect(0,0,size,size,QColor("#d9d9d9"));
  p.setBrush(Qt::white); p.setPen(Qt::NoPen);
  p.drawEllipse(QPointF(size/2.0,size*0.38),size*0.17,size*0.17);
  p.drawEllipse(QPointF(size/2.0,size*1.02),size*0.34,size*0.34);
  return out;
}
static QIcon drawIcon(QString kind,QColor color=QColor("#5a5a5a")){
  QPixmap pm(48,48); pm.fill(Qt::transparent);
  QPainter p(&pm); p.setRenderHint(QPainter::Antialiasing);
  QPen pen(color,3.4,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin); p.setPen(pen); p.setBrush(Qt::NoBrush);
  if(kind=="gear"){
    p.setBrush(color); p.setPen(Qt::NoPen);
    for(int i=0;i<8;i++){ p.save(); p.translate(24,24); p.rotate(i*45);
      p.drawRoundedRect(QRectF(-3,-17,6,8),2,2); p.restore(); }
    p.drawEllipse(QPointF(24,24),11,11);
    p.setCompositionMode(QPainter::CompositionMode_Clear);
    p.drawEllipse(QPointF(24,24),5,5);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
  }else if(kind=="folder"){
    QPainterPath fp; fp.moveTo(6,14); fp.lineTo(19,14); fp.lineTo(23,19); fp.lineTo(42,19);
    fp.lineTo(42,38); fp.lineTo(6,38); fp.closeSubpath(); p.drawPath(fp);
  }else if(kind=="refresh"){
    p.drawArc(QRectF(10,10,28,28),40*16,280*16);
    p.drawLine(QPointF(38,8),QPointF(38,17)); p.drawLine(QPointF(38,8),QPointF(29,8));
  }else if(kind=="search"){
    p.drawEllipse(QPointF(21,21),11,11); p.drawLine(QPointF(29,29),QPointF(40,40));
  }else if(kind=="close"){
    p.drawLine(QPointF(14,14),QPointF(34,34)); p.drawLine(QPointF(34,14),QPointF(14,34));
  }
  return QIcon(pm);
}
class ClickLabel:public QLabel{public: std::function<void()> fn;
  void mousePressEvent(QMouseEvent*)override{ if(fn)fn(); }};

class Win:public QWidget{
public:
  QListWidget *list,*modelList,*popList; QWidget *chatBox,*settings,*pop;
  QVBoxLayout *chatLay; QScrollArea *scroll;
  QLabel *title,*curModel,*statusLab; QTextEdit *input;
  QLineEdit *fName,*fBase,*fKey,*fModel,*search;
  QPushButton *detectBtn,*sendBtn;
  QNetworkAccessManager net; ClickLabel *ownAv;
  QStringList pendingImgs; QWidget *previewRow; QHBoxLayout *previewLay;
  QNetworkReply *curReply=nullptr; QLabel *pendingBubble=nullptr;
  QString streamBuf,streamText; bool sending=false;
  QTimer *resizeTimer;

  Win(){
    setWindowTitle("api接口"); resize(1120,760); setMinimumSize(760,520);
    setStyleSheet(
      "QWidget{font-family:'Microsoft YaHei','Segoe UI';font-size:14px;color:#191919}"
      "QToolTip{background:#4c4c4c;color:white;border:none;padding:4px 8px}"
      "QScrollBar:vertical{background:transparent;width:8px;margin:0}"
      "QScrollBar::handle:vertical{background:#c9c9c9;border-radius:4px;min-height:40px}"
      "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0}"
      "QSplitter::handle{background:#e3e3e3} QSplitter::handle:horizontal{width:1px}"
      "QSplitter::handle:vertical{height:1px}");
    auto *root=new QHBoxLayout(this); root->setContentsMargins(0,0,0,0); root->setSpacing(0);

    // 左窄栏
    auto *rail=new QWidget; rail->setFixedWidth(56);
    rail->setStyleSheet("background:#e6e6e6");
    auto *rl=new QVBoxLayout(rail); rl->setContentsMargins(8,12,8,12); rl->setSpacing(6);
    ownAv=new ClickLabel; ownAv->setFixedSize(40,40); ownAv->setCursor(Qt::PointingHandCursor);
    ownAv->setToolTip("我的头像"); ownAv->fn=[this]{editProfile(true);};
    auto *gear=new QPushButton; gear->setIcon(drawIcon("gear")); gear->setIconSize(QSize(24,24));
    gear->setFixedSize(40,40); gear->setCursor(Qt::PointingHandCursor); gear->setToolTip("设置");
    gear->setStyleSheet("QPushButton{background:transparent;border:none;border-radius:8px}"
                        "QPushButton:hover{background:#d8d8d8}");
    connect(gear,&QPushButton::clicked,this,[this]{toggleSettings();});
    rl->addWidget(ownAv); rl->addStretch(); rl->addWidget(gear);
    root->addWidget(rail);

    auto *split=new QSplitter(Qt::Horizontal);
    // 会话列表
    auto *left=new QWidget; left->setStyleSheet("background:#f7f7f7");
    auto *ll=new QVBoxLayout(left); ll->setContentsMargins(0,0,0,0); ll->setSpacing(0);
    auto *searchBox=new QWidget; auto *sb=new QHBoxLayout(searchBox);
    sb->setContentsMargins(10,10,10,8);
    auto *searchWrap=new QWidget; searchWrap->setStyleSheet("background:white;border-radius:6px");
    auto *sw=new QHBoxLayout(searchWrap); sw->setContentsMargins(8,0,8,0); sw->setSpacing(4);
    auto *sIcon=new QLabel; sIcon->setPixmap(drawIcon("search",QColor("#999999")).pixmap(16,16));
    search=new QLineEdit; search->setPlaceholderText("搜索");
    search->setStyleSheet("QLineEdit{background:transparent;border:none;padding:6px 0;font-size:14px}");
    connect(search,&QLineEdit::textChanged,this,[this](QString){refreshList();});
    sw->addWidget(sIcon); sw->addWidget(search,1); sb->addWidget(searchWrap);
    ll->addWidget(searchBox);
    list=new QListWidget; list->setFrameShape(QFrame::NoFrame);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setStyleSheet("QListWidget{background:#f7f7f7;border:none;outline:none}"
      "QListWidget::item{border:none;padding:0}"
      "QListWidget::item:selected{background:#07c160}"
      "QListWidget::item:hover:!selected{background:#ececec}");
    connect(list,&QListWidget::currentRowChanged,this,[this](int r){
      if(r<0||!list->item(r))return;
      int idx=list->item(r)->data(Qt::UserRole).toInt();
      if(idx==cur){return;}
      cur=idx; refreshList(); refreshChat(); fillSettings(); modelList->clear(); popList->clear(); hidePop();});
    ll->addWidget(list,1);

    // 右侧聊天
    auto *right=new QWidget; right->setStyleSheet("background:#f5f5f5");
    auto *rv=new QVBoxLayout(right); rv->setContentsMargins(0,0,0,0); rv->setSpacing(0);
    auto *head=new QWidget; head->setStyleSheet("background:#f5f5f5;border-bottom:1px solid #e3e3e3");
    auto *hl=new QHBoxLayout(head); hl->setContentsMargins(20,10,16,10); hl->setSpacing(10);
    title=new QLabel; title->setStyleSheet("font-size:17px;font-weight:600;background:transparent");
    curModel=new QLabel; curModel->setStyleSheet("color:#888888;font-size:12px;background:transparent");
    detectBtn=new QPushButton(" 自动检测模型");
    detectBtn->setIcon(drawIcon("refresh",QColor("#333333"))); detectBtn->setIconSize(QSize(15,15));
    detectBtn->setCursor(Qt::PointingHandCursor);
    detectBtn->setStyleSheet("QPushButton{background:white;color:#191919;border:1px solid #e0e0e0;"
      "border-radius:6px;padding:7px 12px;font-size:13px}"
      "QPushButton:hover{background:#f0f0f0} QPushButton:disabled{color:#b2b2b2}");
    connect(detectBtn,&QPushButton::clicked,this,[this]{detect(false);});
    hl->addWidget(title,1); hl->addWidget(curModel); hl->addWidget(detectBtn);
    rv->addWidget(head);

    scroll=new QScrollArea; scroll->setWidgetResizable(true); scroll->setFrameShape(QFrame::NoFrame);
    scroll->setStyleSheet("QScrollArea{background:#f5f5f5;border:none}");
    chatBox=new QWidget; chatBox->setStyleSheet("background:#f5f5f5");
    chatLay=new QVBoxLayout(chatBox); chatLay->setContentsMargins(20,16,20,16);
    chatLay->setSpacing(14); chatLay->setAlignment(Qt::AlignTop);
    scroll->setWidget(chatBox); rv->addWidget(scroll,1);

    // 输入区
    auto *inBox=new QWidget; inBox->setStyleSheet("background:white;border-top:1px solid #e3e3e3");
    auto *iv=new QVBoxLayout(inBox); iv->setContentsMargins(16,6,16,10); iv->setSpacing(2);
    previewRow=new QWidget; previewLay=new QHBoxLayout(previewRow);
    previewLay->setContentsMargins(0,4,0,4); previewLay->setSpacing(8); previewRow->hide();
    iv->addWidget(previewRow);
    auto *tools=new QHBoxLayout; tools->setContentsMargins(0,0,0,0);
    auto *fileBtn=new QPushButton; fileBtn->setIcon(drawIcon("folder")); fileBtn->setIconSize(QSize(23,23));
    fileBtn->setFixedSize(38,34); fileBtn->setCursor(Qt::PointingHandCursor);
    fileBtn->setToolTip("发送图片或文件");
    fileBtn->setStyleSheet("QPushButton{background:transparent;border:none;border-radius:6px}"
                           "QPushButton:hover{background:#f0f0f0}");
    connect(fileBtn,&QPushButton::clicked,this,[this]{pickFile();});
    tools->addWidget(fileBtn); tools->addStretch(); iv->addLayout(tools);
    input=new QTextEdit; input->setPlaceholderText("");
    input->setStyleSheet("QTextEdit{background:transparent;border:none;font-size:15px;padding:2px 0}");
    input->setAcceptRichText(false); input->installEventFilter(this);
    iv->addWidget(input,1);
    auto *sendRow=new QHBoxLayout; sendRow->setContentsMargins(0,2,0,0);
    auto *hint=new QLabel("回车发送，Shift+回车换行");
    hint->setStyleSheet("color:#b2b2b2;font-size:12px;background:transparent");
    sendBtn=new QPushButton("发送"); sendBtn->setCursor(Qt::PointingHandCursor);
    sendBtn->setStyleSheet("QPushButton{background:#e9e9e9;color:#07c160;border:none;border-radius:6px;"
      "padding:7px 28px;font-size:15px} QPushButton:hover{background:#dedede}"
      "QPushButton:disabled{color:#b2b2b2}");
    connect(sendBtn,&QPushButton::clicked,this,[this]{sendMsg();});
    sendRow->addStretch(); sendRow->addWidget(hint); sendRow->addSpacing(12); sendRow->addWidget(sendBtn);
    iv->addLayout(sendRow);

    auto *vsplit=new QSplitter(Qt::Vertical);
    auto *spacer=new QWidget; spacer->setStyleSheet("background:#f5f5f5");
    vsplit->addWidget(spacer); vsplit->addWidget(inBox);
    vsplit->setSizes({0,150}); vsplit->setCollapsible(0,true); vsplit->setCollapsible(1,false);
    rv->addWidget(vsplit);

    split->addWidget(left); split->addWidget(right);
    split->setSizes({272,848}); split->setCollapsible(0,false); split->setCollapsible(1,false);
    root->addWidget(split,1);

    buildSettings(); buildPop();
    qApp->installEventFilter(this);
    resizeTimer=new QTimer(this); resizeTimer->setSingleShot(true);
    connect(resizeTimer,&QTimer::timeout,this,[this]{refreshChat();});

    mergeLoad(exeDataPath()); mergeLoad(appDataPath());
    if(conns.isEmpty()){
      conns={{"tokenrouter","https://api.tokenrouter.cv/v1","","grok-chat-fast",{}},
             {"System Duo","https://app.vllm-sr.ai/v1","","vllm-sr/auto",{}}};
    }
    refreshOwnAvatar(); refreshList(); refreshChat(); fillSettings();
    input->setFocus();
  }

  void refreshOwnAvatar(){
    QPixmap pm=ownAvatar.isEmpty()?QPixmap(":/kirby.jpg"):QPixmap(ownAvatar);
    if(pm.isNull()) pm=QPixmap(":/kirby.jpg");
    ownAv->setPixmap(roundedPix(pm,40));
  }
  QPixmap avatarPix(bool mine,int size=40){
    if(mine){ QPixmap pm=ownAvatar.isEmpty()?QPixmap(":/kirby.jpg"):QPixmap(ownAvatar);
      if(pm.isNull())pm=QPixmap(":/kirby.jpg"); return roundedPix(pm,size); }
    QString av=avatarMap.value(profKey());
    if(!av.isEmpty()&&!QPixmap(av).isNull()) return roundedPix(QPixmap(av),size);
    return blankAvatar(size);
  }
  QPixmap avatarPixFor(int i,int size=44){
    QString av=avatarMap.value(conns[i].base+"|"+conns[i].model);
    if(!av.isEmpty()&&!QPixmap(av).isNull()) return roundedPix(QPixmap(av),size);
    return blankAvatar(size);
  }

  void refreshList(){
    list->blockSignals(true); list->clear();
    QString q=search->text().trimmed();
    for(int i=0;i<conns.size();i++){ auto &c=conns[i];
      QString label=displayName(i);
      if(!q.isEmpty()&&!label.contains(q,Qt::CaseInsensitive)&&!c.name.contains(q,Qt::CaseInsensitive)
         &&!c.model.contains(q,Qt::CaseInsensitive)) continue;
      auto *it=new QListWidgetItem; it->setData(Qt::UserRole,i); it->setSizeHint(QSize(0,66));
      list->addItem(it);
      bool sel=(i==cur);
      auto *w=new QWidget; w->setStyleSheet("background:transparent");
      auto *h=new QHBoxLayout(w); h->setContentsMargins(12,8,12,8); h->setSpacing(11);
      auto *av=new QLabel; av->setFixedSize(44,44); av->setPixmap(avatarPixFor(i));
      av->setStyleSheet("background:transparent");
      auto *col=new QVBoxLayout; col->setSpacing(3); col->setContentsMargins(0,2,0,2);
      auto *n=new QLabel(label);
      n->setStyleSheet(QString("font-size:15px;font-weight:500;background:transparent;color:%1")
                       .arg(sel?"white":"#191919"));
      QString sub=c.model;
      if(!nickMap.value(c.base+"|"+c.model).isEmpty()) sub=c.model;
      else sub=c.name.isEmpty()?c.base:c.name;
      auto *s=new QLabel(sub);
      s->setStyleSheet(QString("font-size:12px;background:transparent;color:%1")
                       .arg(sel?"rgba(255,255,255,0.85)":"#888888"));
      col->addWidget(n); col->addWidget(s);
      h->addWidget(av); h->addLayout(col,1);
      list->setItemWidget(it,w);
      if(sel) list->setCurrentItem(it);
    }
    list->blockSignals(false);
  }

  int bubbleMaxW(){ int w=scroll->viewport()->width(); return qMax(220,int(w*0.62)); }
  void addBubble(const Msg& m){
    if(m.ts>0){
      auto *t=new QLabel(QDateTime::fromMSecsSinceEpoch(m.ts).toString("M月d日 hh:mm"));
      t->setAlignment(Qt::AlignCenter);
      t->setStyleSheet("color:#b2b2b2;font-size:12px;background:transparent");
      chatLay->addWidget(t);
    }
    bool mine=(m.role=="user");
    auto *row=new QWidget; row->setStyleSheet("background:transparent");
    auto *hl=new QHBoxLayout(row); hl->setContentsMargins(0,0,0,0); hl->setSpacing(10);
    auto *av=new ClickLabel; av->setFixedSize(40,40); av->setPixmap(avatarPix(mine));
    av->setCursor(Qt::PointingHandCursor); av->setStyleSheet("background:transparent");
    av->fn=[this,mine]{editProfile(mine);};
    auto *col=new QVBoxLayout; col->setSpacing(6); col->setContentsMargins(0,0,0,0);
    if(!m.img.isEmpty()&&!QPixmap(m.img).isNull()){
      auto *im=new QLabel; QPixmap pm=m.img.startsWith("data:")
        ? QPixmap::fromImage(QImage::fromData(QByteArray::fromBase64(m.img.section(',',1).toLatin1())))
        : QPixmap(m.img);
      if(!pm.isNull()){ im->setPixmap(pm.scaled(280,320,Qt::KeepAspectRatio,Qt::SmoothTransformation));
        im->setStyleSheet("background:transparent"); col->addWidget(im); }
    }
    QLabel* bub=nullptr;
    if(!m.text.isEmpty()){
      bub=new QLabel(m.text); bub->setWordWrap(true);
      bub->setTextInteractionFlags(Qt::TextSelectableByMouse);
      int maxW=bubbleMaxW();
      QFont bf("Microsoft YaHei"); bf.setPixelSize(15);
      int textW=QFontMetrics(bf).boundingRect(QRect(0,0,maxW-28,100000),
                    Qt::TextWordWrap,m.text).width();
      bub->setFixedWidth(qMin(maxW,textW+46));
      QString bg=mine?"#95ec69":"white";
      QString fg=(m.role=="error")?"#c0392b":"#191919";
      bub->setStyleSheet(QString("background:%1;color:%2;border-radius:8px;padding:10px 14px;"
                                 "font-size:15px;line-height:1.5").arg(bg,fg));
      col->addWidget(bub);
    }
    if(mine){ hl->addStretch(); hl->addLayout(col); hl->addWidget(av,0,Qt::AlignTop); }
    else { hl->addWidget(av,0,Qt::AlignTop); hl->addLayout(col); hl->addStretch(); }
    chatLay->addWidget(row);
    scrollBottom();
  }
  void scrollBottom(){
    QTimer::singleShot(40,this,[this]{
      scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());});
  }
  void refreshChat(){
    QLayoutItem*it; while((it=chatLay->takeAt(0))){ if(it->widget())it->widget()->deleteLater(); delete it; }
    pendingBubble=nullptr;
    if(conns.isEmpty())return;
    title->setText(displayName(cur));
    curModel->setText("当前模型："+(conns[cur].model.isEmpty()?"还没选":conns[cur].model));
    if(conns[cur].msgs.isEmpty()){
      auto *c=new QWidget; c->setStyleSheet("background:transparent");
      auto *v=new QVBoxLayout(c); v->setAlignment(Qt::AlignHCenter); v->setSpacing(10);
      v->addSpacing(60);
      auto *av=new ClickLabel; av->setFixedSize(72,72); av->setPixmap(avatarPix(false,72));
      av->setCursor(Qt::PointingHandCursor); av->fn=[this]{editProfile(false);};
      auto *nm=new QLabel(displayName(cur));
      nm->setAlignment(Qt::AlignCenter); nm->setStyleSheet("font-size:18px;font-weight:600;background:transparent");
      auto *tip=new QLabel(conns[cur].key.isEmpty()
        ? "还没填 Key，点左下角齿轮在设置里填上就能聊"
        : "在下面打字直接聊，也可以点文件夹发图片");
      tip->setAlignment(Qt::AlignCenter); tip->setStyleSheet("color:#888888;background:transparent");
      auto *h1=new QHBoxLayout; h1->addStretch(); h1->addWidget(av); h1->addStretch();
      v->addLayout(h1); v->addWidget(nm); v->addWidget(tip);
      chatLay->addWidget(c);
    }
    qint64 lastTs=0;
    for(auto &m:conns[cur].msgs){
      Msg mm=m; if(mm.ts-lastTs<5*60*1000) mm.ts=0; else lastTs=m.ts;
      addBubble(mm);
    }
  }

  // ---------- 设置面板 ----------
  void buildSettings(){
    settings=new QWidget(this); settings->setFixedWidth(380);
    settings->setStyleSheet("background:white;border-left:1px solid #e3e3e3");
    auto *outer=new QVBoxLayout(settings); outer->setContentsMargins(0,0,0,0); outer->setSpacing(0);
    auto *head=new QWidget; head->setStyleSheet("background:white;border-bottom:1px solid #eeeeee");
    auto *hh=new QHBoxLayout(head); hh->setContentsMargins(20,14,12,14);
    auto *h=new QLabel("设置"); h->setStyleSheet("font-size:17px;font-weight:600;background:transparent");
    auto *x=new QPushButton; x->setIcon(drawIcon("close",QColor("#888888"))); x->setIconSize(QSize(18,18));
    x->setFixedSize(34,34); x->setCursor(Qt::PointingHandCursor);
    x->setStyleSheet("QPushButton{background:transparent;border:none;border-radius:6px}"
                     "QPushButton:hover{background:#f0f0f0}");
    connect(x,&QPushButton::clicked,this,[this]{settings->hide();});
    hh->addWidget(h,1); hh->addWidget(x); outer->addWidget(head);

    auto *sa=new QScrollArea; sa->setWidgetResizable(true); sa->setFrameShape(QFrame::NoFrame);
    sa->setStyleSheet("QScrollArea{background:white;border:none}");
    auto *body=new QWidget; body->setStyleSheet("background:white");
    auto *v=new QVBoxLayout(body); v->setContentsMargins(20,16,20,20); v->setSpacing(8);
    auto btnStyle=[](QString bg,QString fg){ return QString(
      "QPushButton{background:%1;color:%2;border:none;border-radius:6px;padding:9px 14px;font-size:14px}"
      "QPushButton:hover{background:%3}").arg(bg,fg,bg=="#07c160"?"#06ad56":"#e2e2e2"); };
    auto *add=new QPushButton("接入新的 API"); add->setStyleSheet(btnStyle("#07c160","white"));
    add->setCursor(Qt::PointingHandCursor);
    connect(add,&QPushButton::clicked,this,[this]{
      conns.push_back({"新API","","","",{}}); cur=conns.size()-1;
      refreshList(); refreshChat(); fillSettings();
      fName->setText("新API"); fBase->clear(); fKey->clear(); fModel->clear();
      modelList->clear(); popList->clear(); saveData();
      fBase->setFocus(); statusLab->setText("填接口地址和 Key，点「自动检测模型」选模型");});
    v->addWidget(add); v->addSpacing(6);
    auto mk=[&](QString label,QString ph,bool pwd=false){
      auto *l=new QLabel(label); l->setStyleSheet("font-size:14px;font-weight:500;background:transparent");
      v->addWidget(l);
      auto *e=new QLineEdit; e->setPlaceholderText(ph);
      if(pwd)e->setEchoMode(QLineEdit::Password);
      e->setStyleSheet("QLineEdit{background:#f7f7f7;border:1px solid #e3e3e3;border-radius:6px;"
                       "padding:9px 11px;font-size:14px}"
                       "QLineEdit:focus{border:1px solid #07c160;background:white}");
      v->addWidget(e); v->addSpacing(4); return e; };
    fName=mk("名字（这个接口的名字）","比如 System Duo");
    fBase=mk("接口地址 Base URL","https://app.vllm-sr.ai/v1");
    auto *tip=new QLabel("只填到 /v1 就行，后面的 /chat/completions 程序自己加。填错了程序会自动纠正。");
    tip->setWordWrap(true); tip->setStyleSheet("color:#888888;font-size:12px;background:transparent");
    v->addWidget(tip);
    fKey=mk("API Key","sk-...",true);
    fModel=mk("模型","点下面自动检测，选一个");
    auto *row=new QHBoxLayout; row->setSpacing(8);
    auto *save=new QPushButton("保存"); save->setStyleSheet(btnStyle("#07c160","white"));
    save->setCursor(Qt::PointingHandCursor);
    connect(save,&QPushButton::clicked,this,[this]{applySettings(true);});
    auto *det=new QPushButton("自动检测模型"); det->setStyleSheet(btnStyle("#f0f0f0","#191919"));
    det->setCursor(Qt::PointingHandCursor);
    connect(det,&QPushButton::clicked,this,[this]{detect(true);});
    row->addWidget(save); row->addWidget(det,1); v->addLayout(row);
    statusLab=new QLabel; statusLab->setWordWrap(true);
    statusLab->setStyleSheet("color:#07c160;font-size:13px;background:transparent");
    v->addWidget(statusLab);
    auto *ml=new QLabel("检测到的模型，点一下切换：");
    ml->setStyleSheet("color:#888888;font-size:13px;background:transparent");
    v->addWidget(ml);
    modelList=new QListWidget; modelList->setMinimumHeight(150);
    modelList->setStyleSheet("QListWidget{background:white;border:1px solid #eeeeee;border-radius:6px;outline:none}"
      "QListWidget::item{padding:9px 12px;border-bottom:1px solid #f5f5f5}"
      "QListWidget::item:selected{background:#e8f8ef;color:#07c160}"
      "QListWidget::item:hover{background:#f7f7f7}");
    connect(modelList,&QListWidget::itemClicked,this,[this](QListWidgetItem*it){
      if(it->data(Qt::UserRole).toBool())return;
      conns[cur].model=it->text(); fModel->setText(it->text());
      saveData(); refreshList(); refreshChat();
      statusLab->setText("已切换到 "+it->text());});
    v->addWidget(modelList);
    auto *row2=new QHBoxLayout; row2->setSpacing(8);
    auto *clear=new QPushButton("清空对话"); clear->setStyleSheet(btnStyle("#f0f0f0","#191919"));
    connect(clear,&QPushButton::clicked,this,[this]{
      if(QMessageBox::question(this,"清空对话","清空这个接口的全部对话？接口本身保留。")==QMessageBox::Yes){
        conns[cur].msgs.clear(); saveData(); refreshChat();}});
    auto *del=new QPushButton("删除此API"); del->setStyleSheet(btnStyle("#f0f0f0","#e64340"));
    connect(del,&QPushButton::clicked,this,[this]{
      if(conns.size()<=1){statusLab->setText("只剩一个接口了，不能删");return;}
      if(QMessageBox::question(this,"删除","删除这个接口和它的对话？")==QMessageBox::Yes){
        conns.remove(cur); cur=0; saveData(); refreshList(); refreshChat(); fillSettings(); modelList->clear(); popList->clear();}});
    row2->addWidget(clear); row2->addWidget(del); v->addLayout(row2);
    auto *row3=new QHBoxLayout; row3->setSpacing(8);
    auto *exp=new QPushButton("导出数据"); exp->setStyleSheet(btnStyle("#f0f0f0","#191919"));
    connect(exp,&QPushButton::clicked,this,[this]{
      bool withKey=QMessageBox::question(this,"导出","导出包含 API Key 吗？\n含 Key 的文件别发给别人。")==QMessageBox::Yes;
      QString p=QFileDialog::getSaveFileName(this,"导出数据","api接口数据.json","JSON (*.json)");
      if(!p.isEmpty()){saveData(withKey,p); statusLab->setText("已导出");}});
    auto *imp=new QPushButton("导入数据"); imp->setStyleSheet(btnStyle("#f0f0f0","#191919"));
    connect(imp,&QPushButton::clicked,this,[this]{
      QString p=QFileDialog::getOpenFileName(this,"导入数据","","JSON (*.json)");
      if(!p.isEmpty()){mergeLoad(p); saveData(); refreshList(); refreshChat(); fillSettings();
        statusLab->setText("已导入合并");}});
    row3->addWidget(exp); row3->addWidget(imp); v->addLayout(row3);
    v->addStretch();
    sa->setWidget(body); outer->addWidget(sa,1);
    settings->hide();
  }
  void buildPop(){
    pop=new QWidget(this); pop->setFixedWidth(360);
    pop->setStyleSheet("background:white;border:1px solid #e3e3e3;border-radius:8px");
    auto *v=new QVBoxLayout(pop); v->setContentsMargins(6,6,6,6); v->setSpacing(2);
    auto *lab=new QLabel("点一个模型切换"); lab->setStyleSheet("color:#888888;font-size:12px;padding:6px 8px;background:transparent");
    v->addWidget(lab);
    popList=new QListWidget; popList->setMaximumHeight(360);
    popList->setStyleSheet("QListWidget{background:white;border:none;outline:none}"
      "QListWidget::item{padding:9px 10px;border-radius:6px}"
      "QListWidget::item:selected{background:#e8f8ef;color:#07c160;font-weight:600}"
      "QListWidget::item:hover{background:#f5f5f5}");
    connect(popList,&QListWidget::itemClicked,this,[this](QListWidgetItem*it){
      if(it->data(Qt::UserRole).toBool())return;
      conns[cur].model=it->text(); fModel->setText(it->text());
      saveData(); refreshList(); refreshChat(); hidePop();});
    v->addWidget(popList); pop->hide();
  }
  void showPop(){
    QPoint p=detectBtn->mapTo(this,QPoint(detectBtn->width()-360,detectBtn->height()+6));
    pop->move(qMax(60,p.x()),p.y()); pop->adjustSize(); pop->show(); pop->raise();
  }
  void hidePop(){ if(pop)pop->hide(); }
  void resizeEvent(QResizeEvent*)override{
    settings->setGeometry(width()-380,0,380,height());
    if(settings->isVisible())settings->raise();
    resizeTimer->start(250);
  }
  void showSettings(){ fillSettings(); settings->setGeometry(width()-380,0,380,height());
    settings->show(); settings->raise(); }
  void toggleSettings(){ settings->isVisible()?settings->hide():showSettings(); }
  bool eventFilter(QObject*o,QEvent*e)override{
    if(e->type()==QEvent::MouseButtonPress){
      auto *me=static_cast<QMouseEvent*>(e);
      QPoint p=mapFromGlobal(me->globalPosition().toPoint());
      if(settings->isVisible()&&!settings->geometry().contains(p)&&p.x()>56) settings->hide();
      if(pop->isVisible()&&!pop->geometry().contains(p)){
        QPoint dp=detectBtn->mapTo(this,QPoint(0,0));
        if(!QRect(dp,detectBtn->size()).contains(p)) hidePop();
      }
    }
    if(e->type()==QEvent::KeyPress){
      auto *ke=static_cast<QKeyEvent*>(e);
      if(ke->key()==Qt::Key_Escape){ settings->hide(); hidePop(); }
      if(o==input&&(ke->key()==Qt::Key_Return||ke->key()==Qt::Key_Enter)
         &&!(ke->modifiers()&Qt::ShiftModifier)){ sendMsg(); return true; }
      if(o==input&&ke->matches(QKeySequence::Paste)){
        const QMimeData* md=QApplication::clipboard()->mimeData();
        if(md->hasImage()){ QImage img=qvariant_cast<QImage>(md->imageData());
          QString path=appDataPath().section('/',0,-2)+"/paste_"+QString::number(QDateTime::currentMSecsSinceEpoch())+".png";
          if(img.save(path)){ addPendingImg(path); return true; } }
      }
    }
    return QWidget::eventFilter(o,e);
  }
  void applySettings(bool announce){
    if(conns.isEmpty())return; auto &c=conns[cur];
    c.name=fName->text().trimmed();
    c.base=normalizeBase(fBase->text());
    c.key=cleanKey(fKey->text());
    c.model=cleanModel(fModel->text());
    fBase->setText(c.base); fKey->setText(c.key); fModel->setText(c.model);
    saveData(); refreshList(); refreshChat();
    if(announce) statusLab->setText(c.key.isEmpty()?"已保存，但还没填 Key":"已保存，可以聊了");
  }
  void fillSettings(){ if(conns.isEmpty())return; auto &c=conns[cur];
    fName->setText(c.name); fBase->setText(c.base); fKey->setText(c.key); fModel->setText(c.model); }

  void editProfile(bool mine){
    QMessageBox box(this);
    box.setWindowTitle(mine?ownNick:displayName(cur));
    box.setText(mine?"我的资料":"对方资料（这个接口+这个模型单独一份）");
    auto *bAv=box.addButton("修改头像",QMessageBox::ActionRole);
    auto *bNick=box.addButton("修改昵称",QMessageBox::ActionRole);
    box.addButton("取消",QMessageBox::RejectRole);
    box.exec();
    if(box.clickedButton()==bNick){
      bool ok; QString curNick=mine?ownNick:nickMap.value(profKey());
      QString n=QInputDialog::getText(this,"修改昵称","昵称（留空恢复默认）：",
                                      QLineEdit::Normal,curNick,&ok);
      if(ok){ if(mine)ownNick=n.isEmpty()?"星之卡比":n; else nickMap[profKey()]=n; }
    }else if(box.clickedButton()==bAv){
      QString p=QFileDialog::getOpenFileName(this,"选择头像","","图片 (*.png *.jpg *.jpeg *.webp *.bmp)");
      if(!p.isEmpty()){ if(mine)ownAvatar=p; else avatarMap[profKey()]=p; }
    }
    saveData(); refreshOwnAvatar(); refreshList(); refreshChat();
  }

  void addPendingImg(QString path){
    pendingImgs.push_back(path); previewRow->show();
    auto *w=new QWidget; auto *h=new QHBoxLayout(w); h->setContentsMargins(0,0,0,0); h->setSpacing(2);
    auto *im=new QLabel; im->setPixmap(QPixmap(path).scaled(64,64,Qt::KeepAspectRatio,Qt::SmoothTransformation));
    auto *x=new QPushButton("×"); x->setFixedSize(20,20);
    x->setStyleSheet("QPushButton{background:#4c4c4c;color:white;border:none;border-radius:10px}");
    connect(x,&QPushButton::clicked,this,[this,path,w]{
      pendingImgs.removeAll(path); w->deleteLater();
      if(pendingImgs.isEmpty())previewRow->hide();});
    h->addWidget(im); h->addWidget(x,0,Qt::AlignTop); previewLay->addWidget(w);
  }
  void pickFile(){
    QString p=QFileDialog::getOpenFileName(this,"选择图片或文件","","图片 (*.png *.jpg *.jpeg *.webp *.bmp *.gif);;所有文件 (*.*)");
    if(p.isEmpty())return;
    if(!QPixmap(p).isNull()){ addPendingImg(p); return; }
    QFile f(p);
    if(f.open(QIODevice::ReadOnly)&&f.size()<200000){
      QString t=QString::fromUtf8(f.readAll());
      if(!t.contains(QChar(0))){ input->setPlainText(t); return; }
    }
    input->setPlainText("[文件] "+p);
  }

  QNetworkRequest makeReq(QString url,int timeoutMs){
    QNetworkRequest r{QUrl(url)};
    r.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
    r.setTransferTimeout(timeoutMs);
    if(!conns[cur].key.isEmpty())
      r.setRawHeader("Authorization",("Bearer "+conns[cur].key).toUtf8());
    return r;
  }
  void detect(bool fromSettings){
    if(conns.isEmpty())return;
    if(fromSettings||settings->isVisible()) applySettings(false);
    auto &c=conns[cur];
    if(c.base.isEmpty()){ showSettings(); statusLab->setText("先填接口地址"); fBase->setFocus(); return; }
    if(c.key.isEmpty()){ showSettings(); statusLab->setText("先填 API Key 再检测"); fKey->setFocus(); return; }
    detectBtn->setEnabled(false); detectBtn->setText(" 检测中…");
    auto fillList=[this](QListWidget* lw,QStringList models,QString err){
      lw->clear();
      if(!err.isEmpty()){ auto *it=new QListWidgetItem(err); it->setData(Qt::UserRole,true); lw->addItem(it); return; }
      for(QString m:models){ auto *it=new QListWidgetItem(m); lw->addItem(it);
        if(m==conns[cur].model) lw->setCurrentItem(it); }
    };
    auto *rep=net.get(makeReq(c.base+"/models",20000));
    connect(rep,&QNetworkReply::finished,this,[this,rep,fromSettings,fillList]{
      QByteArray data=rep->readAll(); int status=rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
      QString netErr=rep->error()==QNetworkReply::NoError?"":rep->errorString();
      rep->deleteLater();
      detectBtn->setEnabled(true); detectBtn->setText(" 自动检测模型");
      QStringList models;
      for(auto v:QJsonDocument::fromJson(data).object()["data"].toArray()){
        QString id=v.toObject()["id"].toString(); if(!id.isEmpty())models.push_back(id); }
      if(models.isEmpty()){
        QString err=friendlyError(status,data,netErr);
        if(fromSettings){ fillList(modelList,{},err); statusLab->setText("检测失败，看下面说明"); }
        else { fillList(popList,{},err); showPop(); }
        return;
      }
      std::sort(models.begin(),models.end(),[](const QString&a,const QString&b){
        bool aa=a.contains("auto"),bb=b.contains("auto");
        if(aa!=bb)return aa; return a<b; });
      fillList(modelList,models,""); fillList(popList,models,"");
      statusLab->setText("检测到 "+QString::number(models.size())+" 个模型，点一个切换");
      if(!fromSettings) showPop();
      saveData();
    });
  }

  void sendMsg(){
    if(sending||conns.isEmpty())return;
    QString text=input->toPlainText().trimmed();
    if(text.isEmpty()&&pendingImgs.isEmpty())return;
    auto &c=conns[cur];
    if(c.base.isEmpty()||c.key.isEmpty()||c.model.isEmpty()){
      showSettings();
      statusLab->setText(c.key.isEmpty()?"先填 API Key，保存后再发"
                        :c.model.isEmpty()?"先点自动检测模型选一个模型":"先填接口地址");
      return;
    }
    input->clear();
    QStringList imgs=pendingImgs; pendingImgs.clear(); previewRow->hide();
    QLayoutItem*it; while((it=previewLay->takeAt(0))){ if(it->widget())it->widget()->deleteLater(); delete it; }
    qint64 now=QDateTime::currentMSecsSinceEpoch();
    if(imgs.isEmpty()){ c.msgs.push_back({"user",text,"",now}); addBubble(c.msgs.last()); }
    else for(int i=0;i<imgs.size();i++){
      c.msgs.push_back({"user",i==0?text:"",imgs[i],now}); addBubble(c.msgs.last()); }
    saveData();

    QJsonArray ms;
    int start=qMax(0,(int)c.msgs.size()-30);
    for(int i=start;i<c.msgs.size();i++){ auto &m=c.msgs[i];
      if(m.role=="error") continue;
      QJsonObject o; o["role"]=m.role;
      if(!m.img.isEmpty()&&QFile::exists(m.img)){
        QFile f(m.img); f.open(QIODevice::ReadOnly);
        QString mime=m.img.endsWith(".png",Qt::CaseInsensitive)?"image/png":"image/jpeg";
        QJsonArray content;
        if(!m.text.isEmpty()){ QJsonObject t; t["type"]="text"; t["text"]=m.text; content.append(t); }
        QJsonObject im; im["type"]="image_url";
        QJsonObject iu; iu["url"]="data:"+mime+";base64,"+QString::fromLatin1(f.readAll().toBase64());
        im["image_url"]=iu; content.append(im); o["content"]=content;
      }else o["content"]=m.text;
      ms.append(o); }
    QJsonObject body; body["model"]=c.model; body["messages"]=ms; body["stream"]=true;

    // 待回复气泡
    Msg pm{"assistant","正在想…","",0};
    int before=chatLay->count(); addBubble(pm);
    // 找到刚加的气泡 label
    pendingBubble=nullptr;
    if(chatLay->count()>before){
      auto *row=chatLay->itemAt(chatLay->count()-1)->widget();
      for(auto *lab:row->findChildren<QLabel*>())
        if(lab->text()=="正在想…") pendingBubble=lab;
    }
    sending=true; sendBtn->setEnabled(false); sendBtn->setText("发送中");
    streamBuf.clear(); streamText.clear();
    int connIdx=cur;
    curReply=net.post(makeReq(c.base+"/chat/completions",180000),QJsonDocument(body).toJson());
    auto *rep=curReply;
    connect(rep,&QNetworkReply::readyRead,this,[this,rep]{
      streamBuf+=QString::fromUtf8(rep->readAll());
      int pos;
      while((pos=streamBuf.indexOf('\n'))>=0){
        QString line=streamBuf.left(pos).trimmed(); streamBuf.remove(0,pos+1);
        if(!line.startsWith("data:")) continue;
        QString payload=line.mid(5).trimmed();
        if(payload=="[DONE]") continue;
        auto delta=QJsonDocument::fromJson(payload.toUtf8()).object()
                     ["choices"].toArray().first().toObject()["delta"].toObject();
        QString piece=delta["content"].toString();
        if(!piece.isEmpty()){ streamText+=piece;
          if(pendingBubble){ pendingBubble->setText(streamText);
            int maxW=bubbleMaxW();
            int tw=QFontMetrics([]{QFont f("Microsoft YaHei");f.setPixelSize(15);return f;}())
                     .boundingRect(QRect(0,0,maxW-28,100000),Qt::TextWordWrap,streamText).width();
            pendingBubble->setFixedWidth(qMin(maxW,tw+46));
            scrollBottom(); } }
      }
    });
    connect(rep,&QNetworkReply::finished,this,[this,rep,connIdx]{
      QByteArray rest=rep->readAll();
      int status=rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
      QString netErr=rep->error()==QNetworkReply::NoError?"":rep->errorString();
      rep->deleteLater(); curReply=nullptr; sending=false;
      sendBtn->setEnabled(true); sendBtn->setText("发送");
      QString ans=streamText;
      if(ans.isEmpty()&&!rest.isEmpty()){
        // 非流式返回
        auto root=QJsonDocument::fromJson(rest).object();
        ans=root["choices"].toArray().first().toObject()["message"].toObject()["content"].toString();
        if(ans.isEmpty()) ans=root["choices"].toArray().first().toObject()["text"].toString();
      }
      if(ans.isEmpty()&&!streamBuf.trimmed().isEmpty()&&!streamBuf.contains("data:")){
        auto root=QJsonDocument::fromJson(streamBuf.toUtf8()).object();
        ans=root["choices"].toArray().first().toObject()["message"].toObject()["content"].toString();
      }
      qint64 ts=QDateTime::currentMSecsSinceEpoch();
      if(ans.isEmpty()){
        QByteArray all=rest.isEmpty()?streamBuf.toUtf8():rest;
        conns[connIdx].msgs.push_back({"error",friendlyError(status,all,netErr),"",ts});
      }else conns[connIdx].msgs.push_back({"assistant",ans,"",ts});
      saveData();
      if(connIdx==cur) refreshChat();
    });
  }
};
int main(int argc,char**argv){
  QApplication app(argc,argv);
  app.setApplicationName("api接口");
  app.setOrganizationName("api接口");
  app.setWindowIcon(QIcon(roundedPix(QPixmap(":/kirby.jpg"),64)));
  QFont f("Microsoft YaHei",10); app.setFont(f);
  Win w; w.show();
  if(qEnvironmentVariableIsSet("API_DEMO")){
    conns[cur].msgs={{"user","你好，你是什么模型？","",QDateTime::currentMSecsSinceEpoch()-60000},
                     {"assistant","你好，我是这个接口里选的模型。填好地址和 Key 就能正常聊，点右上角可以自动检测切换模型。","",QDateTime::currentMSecsSinceEpoch()}};
    w.refreshChat();
  }
  if(qEnvironmentVariableIsSet("API_SETTINGS")) w.showSettings();
  QString autoSend=qEnvironmentVariable("API_AUTOSEND");
  if(!autoSend.isEmpty()) QTimer::singleShot(500,&w,[&w,autoSend]{
    w.input->setPlainText(autoSend); w.sendMsg(); });
  QString shot=qEnvironmentVariable("API_SHOT");
  if(!shot.isEmpty()) QTimer::singleShot(autoSend.isEmpty()?900:4000,&w,[&w,shot]{
    w.grab().save(shot); qApp->quit(); });
  return app.exec();
}
