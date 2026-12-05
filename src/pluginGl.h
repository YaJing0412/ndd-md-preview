#pragma once
// pluginGl.h —— 从 notepad-- 官方源码 src/pluginGl.h 复制而来（GPL-3.0）。
// 作用：让插件 DLL 与宿主使用同一份 NDD_PROC_DATA 结构定义。

#include <QString>
#include <QMenu>

struct ndd_proc_data
{
	QString m_strPlugName;   // 插件显示名称
	QString m_strFilePath;   // 当前文件全路径
	QString m_strComment;    // 插件说明
	QString m_version;       // 版本号
	QString m_auther;        // 作者
	int m_menuType;          // 0=只加一个菜单项；1=插件自己建二级菜单
	QMenu* m_rootMenu;       // m_menuType==1 时为插件的菜单根节点

	ndd_proc_data(): m_rootMenu(nullptr), m_menuType(0)
	{
	}
};

typedef struct ndd_proc_data NDD_PROC_DATA;

typedef bool (*NDD_PROC_IDENTIFY_CALLBACK)(NDD_PROC_DATA* pProcData);
typedef void (*NDD_PROC_FOUND_CALLBACK)(NDD_PROC_DATA* pProcData, void* pUserData);